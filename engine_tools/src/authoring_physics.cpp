#include "authoring_physics.hpp"

#include "authoring_asset_wire.hpp"
#include "authoring_wire.hpp"
#include "shark/input_actions.hpp"
#include "shark/physics.hpp"
#include "shark/prepared_scene.hpp"
#include "shark/script_runtime.hpp"
#include "shark/time.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <utility>

namespace shark::tools {
namespace {
using Json = nlohmann::json;
struct Failure {
    Error error;
};
template <class T> T take(Result<T> result) {
    if (!result)
        throw Failure{std::move(result).error()};
    return std::move(result).value();
}
void take(Result<void> result) {
    if (!result)
        throw Failure{std::move(result).error()};
}
[[noreturn]] void reject(const char* message, ErrorCode code = ErrorCode::conflict) {
    throw Failure{{code, message, {.operation = "authoring.physics"}}};
}
void fields(const Json& value, std::initializer_list<std::string_view> allowed) {
    take(authoring_asset_wire::require_fields(value, allowed));
}
const Json& required(const Json& value, const char* key) {
    if (!value.contains(key))
        reject("Missing physics operation parameter", ErrorCode::invalid_argument);
    return value.at(key);
}
StableId id(const Json& value) {
    if (!value.is_string())
        reject("Expected a stable UUID", ErrorCode::invalid_argument);
    return take(StableId::parse(value.get_ref<const std::string&>()));
}
std::uint64_t decimal(const Json& value) {
    if (!value.is_string())
        reject("Physics counters require canonical decimal strings", ErrorCode::invalid_argument);
    const auto& text = value.get_ref<const std::string&>();
    if (text.empty() || text.front() < '0' || text.front() > '9')
        reject("Invalid physics decimal counter", ErrorCode::invalid_argument);
    std::uint64_t number{};
    const auto result = std::from_chars(text.data(), text.data() + text.size(), number);
    if (text.empty() || (text.size() > 1 && text.front() == '0') || result.ec != std::errc{} ||
        result.ptr != text.data() + text.size() || text.front() == '-')
        reject("Invalid physics decimal counter", ErrorCode::invalid_argument);
    return number;
}
MonotonicTime sample_time(const Json& parameters) {
    const auto ns = decimal(required(parameters, "now_ns"));
    if (ns > static_cast<std::uint64_t>(MonotonicTime::max().count()))
        reject("Offline time exceeds signed nanoseconds", ErrorCode::invalid_argument);
    return MonotonicTime{static_cast<MonotonicTime::rep>(ns)};
}
std::size_t index(const Json& value, std::size_t maximum) {
    return take(authoring_asset_wire::parse_index(value, maximum, "/params"));
}
double scalar(const Json& value) {
    if (!value.is_number())
        reject("Physics coordinates require finite numbers", ErrorCode::invalid_argument);
    const auto result = value.get<double>();
    if (!std::isfinite(result))
        reject("Physics coordinates require finite numbers", ErrorCode::invalid_argument);
    return result;
}
math::Vec3 vector3(const Json& value) {
    if (!value.is_array() || value.size() != 3)
        reject("Physics vectors require three finite numbers", ErrorCode::invalid_argument);
    return {scalar(value[0]), scalar(value[1]), scalar(value[2])};
}
Json vector_json(math::Vec3 value) {
    return Json::array({value.x, value.y, value.z});
}
Json transform_json(const Transform& value) {
    return {{"translation", vector_json(value.translation)},
            {"rotation",
             Json::array({value.rotation.x, value.rotation.y, value.rotation.z, value.rotation.w})},
            {"scale", vector_json(value.scale)}};
}
Json participant(const PhysicsContactParticipant& value) {
    return {{"entity_id", std::get<AuthoredEntityId>(value.entity.identity).value().to_string()},
            {"is_trigger", value.is_trigger}};
}
Json event_json(const PhysicsContactEvent& value) {
    return {
        {"sequence", std::to_string(value.sequence)},
        {"tick", std::to_string(value.completed_tick)},
        {"phase", value.phase == PhysicsContactPhase::enter ? "enter" : "exit"},
        {"cause", value.cause == PhysicsContactCause::simulation ? "simulation" : "body_removed"},
        {"first", participant(value.first)},
        {"second", participant(value.second)}};
}
Json script_logs_json(const std::vector<ScriptLogEntry>& logs) {
    Json result = Json::array();
    for (const auto& entry : logs) {
        const char* phase = "load";
        switch (entry.phase) {
        case ScriptPhase::load:
            phase = "load";
            break;
        case ScriptPhase::init:
            phase = "init";
            break;
        case ScriptPhase::update:
            phase = "update";
            break;
        case ScriptPhase::fixed_update:
            phase = "fixed_update";
            break;
        case ScriptPhase::contact:
            phase = "contact";
            break;
        case ScriptPhase::destroy:
            phase = "destroy";
            break;
        }
        result.push_back(
            {{"entity_id", std::get<AuthoredEntityId>(entry.entity.identity).value().to_string()},
             {"phase", phase},
             {"tick", std::to_string(entry.tick)},
             {"message", entry.message}});
    }
    return result;
}
constexpr double script_delta = 1.0 / 60.0;
constexpr std::size_t maximum_ticks = 8;
constexpr std::size_t maximum_events_per_tick = 128;
// Retain values only. A lost Stop reply can be reconstructed even if encoding
// failed after the last native owner was released.
struct PlayTeardown {
    ScriptStopReport scripts;
    std::vector<ScriptLogEntry> logs;
    bool scripts_closed{};
    bool physics_closed{};
    bool scene_closed{};
    std::optional<Error> error;

    // Each owner must still be released when an earlier stage failed.
    template <class F> bool attempt(F&& release) noexcept {
        try {
            return release();
        } catch (Failure& failure) {
            if (!error)
                error = std::move(failure.error);
        } catch (...) {
            // A false stage flag still identifies an interrupted release.
        }
        return false;
    }
};

struct StoppedPlay {
    StableId session;
    SceneRevision revision;
    std::uint64_t tick;
    PlayTeardown teardown{};

    // Status keeps a bounded Stop summary. Exact Stop replay supplies the
    // complete teardown diagnostics without duplicating them in every read.
    Json summary() const {
        return {{"op", "stop"},
                {"completed", true},
                {"play_state", "edit"},
                {"success",
                 teardown.scripts_closed && teardown.physics_closed && teardown.scene_closed},
                {"session_id", session.to_string()},
                {"tick", std::to_string(tick)},
                {"script_error_count", teardown.scripts.errors.size()},
                {"script_discarded", teardown.scripts.discarded}};
    }

    Json receipt() const {
        const auto& result = teardown;
        Json errors = Json::array();
        for (const auto& error : result.scripts.errors)
            errors.push_back(authoring_asset_wire::error_json(error));
        auto reply = summary();
        reply.update(Json{{"active", false},
                          {"runtime_revision", authoring_wire::revision_json(revision)},
                          {"script_logs", script_logs_json(result.logs)},
                          {"script_errors", std::move(errors)},
                          {"teardown",
                           {{"scripts_closed", result.scripts_closed},
                            {"physics_closed", result.physics_closed},
                            {"scene_closed", result.scene_closed},
                            {"error", result.error ? authoring_asset_wire::error_json(*result.error)
                                                   : Json(nullptr)}}}});
        return reply;
    }
};

// Retain the display state by value in each receipt. Window suspension never
// changes the user's choice of Play or Pause.
struct PlayTiming {
    MonotonicTime now{};
    bool running{};
    bool blocked{};
    double alpha{1};

    const char* state(bool faulted) const noexcept {
        if (faulted)
            return "faulted";
        if (!running)
            return "paused";
        return blocked ? "blocked" : "running";
    }
    Json json() const {
        return {{"now_ns", std::to_string(now.count())},
                {"running", running},
                {"blocked", blocked},
                {"alpha", alpha}};
    }
};
struct PlayPass {
    MonotonicTime now;
    bool running;
    bool blocked{};
    std::size_t steps{};
};

const std::string& input_text(const Json& value) {
    if (!value.is_string())
        reject("Action names and edges require strings", ErrorCode::invalid_argument);
    return value.get_ref<const std::string&>();
}
InputActions play_actions(const Json& parameters) {
    if (!parameters.contains("action_names"))
        return take(InputActions::create(default_play_actions));
    const auto& names = parameters.at("action_names");
    if (!names.is_array() || names.empty() || names.size() > maximum_input_actions)
        reject("Play requires 1..64 action names", ErrorCode::invalid_argument);
    std::array<std::string_view, maximum_input_actions> catalog{};
    for (std::size_t i = 0; i < names.size(); ++i)
        catalog[i] = input_text(names[i]);
    return take(InputActions::create(std::span{catalog}.first(names.size())));
}
ActionEdge parse_edge(const Json& value) {
    const auto& edge = input_text(value);
    if (edge == "press")
        return ActionEdge::press;
    if (edge == "release")
        return ActionEdge::release;
    if (edge == "repeat")
        return ActionEdge::repeat;
    if (edge == "hold")
        return ActionEdge::hold;
    reject("Unknown action edge", ErrorCode::invalid_argument);
}

// Validate on a copy before publishing the operation or spending its sequence.
// Event names are borrowed only while the JSON request remains in scope.
void prepare_input(InputActions& actions, const Json& parameters, const PlayPass& pass) {
    bool cancel = pass.blocked || parameters.at("op") == "pause";
    if (parameters.contains("cancel_input")) {
        const auto& value = parameters.at("cancel_input");
        if (!value.is_boolean())
            reject("cancel_input requires a boolean", ErrorCode::invalid_argument);
        cancel = cancel || value.get<bool>();
    }
    if (parameters.contains("input")) {
        if (cancel || (!pass.running && !pass.steps))
            reject("Input requires an unblocked running poll or explicit step");
        const auto& input = parameters.at("input");
        if (!input.is_array() || input.size() > maximum_action_events)
            reject("Expected up to 256 input changes", ErrorCode::invalid_argument);
        std::array<ActionEvent, maximum_action_events> events{};
        for (std::size_t i = 0; i < input.size(); ++i) {
            fields(input[i], {"action", "edge"});
            events[i] = {input_text(required(input[i], "action")),
                         parse_edge(required(input[i], "edge"))};
        }
        if (!input.empty())
            take(actions.stage(std::span{events}.first(input.size())));
    }
    if (cancel)
        actions.cancel_pending();
}

// Own the complete offline island from first load through discard. The
// authored Scene, history and project writer are never simulation inputs.
struct PlaySession {
    const StableId session;
    const SceneRevision source;
    const AuthoredEntityId camera;
    const AssetTargetProfile target;
    std::unique_ptr<LoadedPreparedScene> loaded;
    std::vector<AuthoredEntityId> entities;
    std::map<AuthoredEntityId, PhysicsBodyHandle> bodies;
    std::unique_ptr<PhysicsWorld> world;
    std::unique_ptr<ScriptRuntime> scripts;
    std::uint64_t tick{0};
    std::uint64_t next_sequence{1};
    bool faulted{false};

    std::unique_ptr<OfflineScheduler> scheduler;
    PlayTiming timing;
    InputActions actions;

    PlaySession(const ClientExportRequest& request, std::optional<MonotonicTime> origin,
                InputActions input)
        : session(take(generate_stable_id())), source(request.scene_revision),
          camera(request.camera), target(request.target),
          scheduler(take(OfflineScheduler::create(origin.value_or(MonotonicTime{})))),
          timing{origin.value_or(MonotonicTime{}), origin.has_value()}, actions(std::move(input)) {
        // A legacy start is paused even if Resume is its first operation.
        if (!origin)
            take(scheduler->poll(
                {}, [](std::uint64_t) { return Result<void>{}; }, OfflineControl{true, false}));
    }

    PlayPass plan(std::string_view op, const Json& parameters, std::size_t ticks) const {
        if (op == "step") {
            if (timing.running)
                reject("Pause before stepping");
            return {timing.now, false, false, ticks};
        }
        if (op == "poll") {
            fields(parameters, {"op", "session_id", "sequence", "expected_tick", "now_ns",
                                "blocked", "input", "cancel_input"});
            const auto& blocked = required(parameters, "blocked");
            if (!blocked.is_boolean())
                reject("Offline poll requires a boolean blocked flag", ErrorCode::invalid_argument);
            return {sample_time(parameters), timing.running, blocked.get<bool>()};
        }
        if (op == "single_step")
            fields(parameters,
                   {"op", "session_id", "sequence", "expected_tick", "now_ns", "input"});
        else
            fields(parameters, {"op", "session_id", "sequence", "expected_tick", "now_ns"});
        const auto now = sample_time(parameters);
        if (op == "pause") {
            if (!timing.running)
                reject("Play is already paused");
            return {now, false};
        }
        if (timing.running)
            reject("Pause before resuming or single stepping");
        return {now, op == "resume", false, op == "single_step" ? 1u : 0u};
    }

    StepReport advance(PlayPass pass, const TickCallback& callback) {
        const OfflineControl control{!pass.running || pass.blocked, pass.steps != 0};
        timing.now = std::max(timing.now, pass.now);
        timing.running = pass.running;
        timing.blocked = pass.blocked;
        // Explicit batches are one operation, with a paused scheduler pass per tick.
        auto report = take(scheduler->poll(pass.now, callback, control));
        for (std::size_t i = 1; i < pass.steps; ++i)
            report.executed += take(scheduler->poll(pass.now, callback, control)).executed;
        // Alpha 1 displays the committed pose. Hold it through the first
        // resumed frames or interpolation would rewind to the previous tick.
        if (control.paused)
            timing.alpha = 1;
        else if (report.executed || timing.alpha < 1)
            timing.alpha = report.interpolation_alpha();
        return report;
    }

    SceneRevision revision() const {
        const auto state = take(loaded->scene().stats());
        return {state.instance, state.revision};
    }

    void initialize(
        const PreparedClientExport& candidate,
        const std::function<Result<std::vector<ScriptSourceSnapshot>>(Scene&)>& capture_scripts) {
        std::vector<PreparedAssetInput> inputs;
        inputs.reserve(candidate.meshes().size());
        for (const auto& mesh : candidate.meshes())
            inputs.push_back({mesh.asset, mesh.payload});
        const auto prepared = take(PreparedAssets::create(inputs));
        loaded = take(LoadedPreparedScene::load(candidate.scene_payload(), prepared));
        PhysicsWorldConfig config;
        config.max_bodies = 128;
        config.max_body_pairs = 512;
        config.max_contact_constraints = 256;
        config.max_contact_pairs = 64;
        config.max_queued_events = 128;
        world = take(PhysicsWorld::create(config));
        auto& scene = loaded->scene();
        const auto state = take(scene.stats());
        if (state.instance == source.scene_instance || state.pending_mutations)
            reject("Play requires a fresh runtime Scene at a mutation boundary");
        entities.reserve(state.live_entities);
        take(scene.visit_entities([&](const EntityReference& entity) -> Result<void> {
            const auto entity_state = scene.entity_state(entity.handle);
            if (!entity_state)
                return entity_state.error();
            const auto entity_id = std::get<AuthoredEntityId>(entity.identity);
            entities.push_back(entity_id);
            if (entity_state.value().rigid_body) {
                auto body = world->create_body(scene, entity.handle);
                if (!body)
                    return body.error();
                bodies.emplace(entity_id, body.value());
            }
            return {};
        }));
        take(world->begin_simulation(scene));
        const auto sources = take(capture_scripts(scene));
        scripts = take(ScriptRuntime::create(scene, sources));
        take(scripts->start(scene, *world));
        const auto simulation = take(world->stats());
        const auto lua = take(scripts->stats());
        if (!simulation.simulating || simulation.faulted || simulation.completed_ticks ||
            simulation.bodies != bodies.size() || !lua.started || lua.faulted ||
            lua.initialized != lua.scripts || lua.initial_revision != revision() ||
            lua.profile != ScriptProfile::client_presentation)
            reject("Offline play did not initialize a complete runtime",
                   ErrorCode::execution_failed);
    }

    void discard(PlayTeardown& result) noexcept {
        if (scripts) {
            result.scripts_closed = result.attempt([&] {
                auto stopped = scripts->stop(loaded->scene(), *world);
                if (stopped) {
                    result.scripts = std::move(stopped).value();
                } else {
                    result.scripts.discarded = take(scripts->close());
                    result.scripts.errors.push_back(std::move(stopped).error());
                }
                result.logs = take(scripts->take_logs());
                const auto state = take(scripts->stats());
                return state.closed && state.initialized == 0;
            });
            scripts.reset();
        }
        if (world) {
            result.physics_closed = result.attempt([&] {
                take(world->close());
                const auto state = take(world->stats());
                return state.closed && !state.simulating && state.bodies == 0 &&
                       state.pending_events == 0 && state.active_contact_pairs == 0;
            });
            world.reset();
        }
        if (loaded) {
            result.scene_closed = result.attempt([&] {
                auto& scene = loaded->scene();
                take(scene.close());
                const auto state = take(scene.stats());
                return state.closed && state.live_entities == 0 && state.pending_mutations == 0;
            });
            loaded.reset();
        }
    }

    ~PlaySession() {
        // Failed admission, project close and EOF have no Stop caller.
        if (loaded) {
            PlayTeardown ignored;
            discard(ignored);
        }
    }
};
} // namespace

struct AuthoringPhysics::Impl {
    struct Operation {
        StableId session;
        std::uint64_t sequence;
        Json input;
        std::uint64_t tick;
        std::vector<PhysicsContactEvent> events;
        std::vector<ScriptLogEntry> script_logs;
        std::optional<Error> error;
        bool faulted{false};
        PlayTiming timing{};
        std::uint32_t executed{};
        std::optional<StepReport> report{};
    };
    std::uint64_t generation{0};
    std::unique_ptr<PlaySession> runtime;
    std::optional<Json> last_start_input;
    std::optional<Json> last_start;
    std::optional<Operation> last_operation;
    std::optional<StoppedPlay> last_stop;

    Json controls() const {
        if (!runtime)
            return Json::array({"start"});
        if (runtime->faulted)
            return Json::array({"stop"});
        if (runtime->timing.running)
            return Json::array({"poll", "pause", "stop"});
        return Json::array({"poll", "resume", "single_step", "step", "remove", "stop"});
    }
    Json operation_json() const {
        if (!last_operation)
            return nullptr;
        const auto& value = *last_operation;
        Json events = Json::array();
        for (const auto& event : value.events)
            events.push_back(event_json(event));
        return {{"completed", true},
                {"success", !value.error},
                {"play_state", value.timing.state(value.faulted)},
                {"faulted", value.faulted},
                {"session_id", value.session.to_string()},
                {"sequence", std::to_string(value.sequence)},
                {"op", value.input.at("op")},
                {"timing", value.timing.json()},
                {"executed", value.executed},
                {"discarded", value.report ? Json(value.report->discarded) : Json(nullptr)},
                {"clamped_delta", value.report ? Json(value.report->clamped_delta) : Json(nullptr)},
                {"tick", std::to_string(value.tick)},
                {"next_sequence", std::to_string(value.sequence + 1)},
                {"events", std::move(events)},
                {"script_logs", script_logs_json(value.script_logs)},
                {"error",
                 value.error ? authoring_asset_wire::error_json(*value.error) : Json(nullptr)}};
    }
    Json status(const AuthoredScene& owner) const {
        const auto mutations = take(owner.mutation_status());
        return {{"owner_scope", mutations.scope.value().to_string()},
                {"generation", std::to_string(generation)},
                {"active", runtime != nullptr},
                {"play_state", runtime ? runtime->timing.state(runtime->faulted) : "edit"},
                {"available_controls", controls()},
                {"action_names", runtime ? Json(runtime->actions.names()) : Json::array()},
                {"last_stop", last_stop ? last_stop->summary() : Json(nullptr)},
                {"timing", runtime ? runtime->timing.json() : Json(nullptr)},
                {"session_id", runtime ? Json(runtime->session.to_string()) : Json(nullptr)},
                {"source_revision",
                 runtime ? authoring_wire::revision_json(runtime->source) : Json(nullptr)},
                {"runtime_revision",
                 runtime ? authoring_wire::revision_json(runtime->revision()) : Json(nullptr)},
                {"scripts", runtime ? take(runtime->scripts->stats()).initialized : 0},
                {"tick", std::to_string(runtime ? runtime->tick : 0)},
                {"next_sequence", std::to_string(runtime ? runtime->next_sequence : 1)},
                {"faulted", runtime && runtime->faulted},
                {"bodies", runtime ? runtime->bodies.size() : 0},
                {"entity_count", runtime ? runtime->entities.size() : 0},
                {"limits",
                 {{"tick_hz", 60},
                  {"bodies", 128},
                  {"contact_pairs", 64},
                  {"events_per_operation", 1024},
                  {"ticks_per_operation", maximum_ticks},
                  {"actions", maximum_input_actions},
                  {"input_events", maximum_action_events},
                  {"query_entities", 128},
                  {"query_hits", 128},
                  {"script_instances", ScriptRuntimeConfig{}.max_scripts},
                  {"script_sources", script_runtime_maximum_sources},
                  {"script_source_bytes", script_runtime_maximum_source_bytes},
                  {"script_total_source_bytes", script_runtime_maximum_total_source_bytes},
                  {"script_logs_per_operation", script_runtime_maximum_logs},
                  {"script_log_bytes_per_operation", script_runtime_maximum_log_bytes},
                  {"script_log_message_bytes", script_runtime_maximum_log_message_bytes}}},
                {"last_start", last_start ? *last_start : Json(nullptr)},
                {"last_operation", operation_json()}};
    }
    PlaySession& current(const Json& parameters) {
        const auto session = id(required(parameters, "session_id"));
        if (!runtime || runtime->session != session)
            reject("Physics preview session is no longer active");
        return *runtime;
    }
    Json
    start(const Json& parameters, const AuthoredScene& owner, AuthoringAssets& assets,
          bool& changed, const std::function<Result<void>()>& validate_source,
          const std::function<Result<std::vector<ScriptSourceSnapshot>>(Scene&)>& capture_scripts,
          const std::function<Result<void>()>& validate_scripts) {
        fields(parameters, {"op", "owner_scope", "expected_generation", "expected_revision",
                            "camera", "target", "now_ns", "action_names"});
        const auto origin =
            parameters.contains("now_ns") ? std::optional{sample_time(parameters)} : std::nullopt;
        const auto scope = id(required(parameters, "owner_scope"));
        const auto expected_generation = decimal(required(parameters, "expected_generation"));
        const auto expected =
            take(authoring_wire::parse_revision(required(parameters, "expected_revision")));
        const AuthoredEntityId camera{id(required(parameters, "camera"))};
        const auto target =
            take(authoring_asset_wire::parse_target(required(parameters, "target")));
        if (scope != take(owner.mutation_status()).scope.value())
            reject("Physics start belongs to another authored owner");
        if (last_start_input && *last_start_input == parameters) {
            changed = true; // An encoding failure must reconcile this prior admission.
            return *last_start;
        }
        if (runtime || expected_generation != generation ||
            generation == std::numeric_limits<std::uint64_t>::max())
            reject("Stop the active preview and observe its current generation before starting");
        auto actions = play_actions(parameters);
        const auto candidate = assets.prepare_current_export(owner, camera, expected, target);
        auto next = std::make_unique<PlaySession>(candidate.request(), origin, std::move(actions));
        next->initialize(candidate, capture_scripts);
        const auto logs = take(next->scripts->take_logs());
        take(assets.validate_export(candidate, owner));
        take(validate_source());
        take(validate_scripts());
        Json receipt{{"op", "start"},
                     {"completed", true},
                     {"play_state", next->timing.state(false)},
                     {"success", true},
                     {"session_id", next->session.to_string()},
                     {"generation", std::to_string(generation + 1)},
                     {"source_revision", authoring_wire::revision_json(expected)},
                     {"runtime_revision", authoring_wire::revision_json(next->revision())},
                     {"tick", "0"},
                     {"timing", next->timing.json()},
                     {"action_names", next->actions.names()},
                     {"next_sequence", "1"},
                     {"script_logs", script_logs_json(logs)}};
        auto input = parameters;
        // All receipt/input allocations precede publication. A lost output is reconciled by status
        // or exact start replay.
        last_start_input.emplace(std::move(input));
        last_start.emplace(std::move(receipt));
        last_operation.reset();
        last_stop.reset();
        ++generation;
        runtime = std::move(next);
        changed = true;
        return *last_start;
    }
    Json execute(const Json& parameters, std::string_view op, bool& changed) {
        auto& value = current(parameters);
        const auto sequence = decimal(required(parameters, "sequence"));
        const auto expected = decimal(required(parameters, "expected_tick"));
        // JSON numeric equality permits 1.0 == 1. Check the typed batch count
        // even on replay, before comparing the rest of the exact request.
        std::size_t ticks = 0;
        if (op == "step") {
            fields(parameters, {"op", "session_id", "sequence", "expected_tick", "ticks", "input"});
            ticks = index(required(parameters, "ticks"), maximum_ticks);
            if (ticks == 0)
                reject("Physics step batch must contain 1..8 ticks", ErrorCode::invalid_argument);
        }
        if (last_operation && last_operation->session == value.session &&
            last_operation->sequence == sequence) {
            if (last_operation->input != parameters)
                reject("Physics sequence was already used with different input");
            changed = true;
            return operation_json();
        }
        if (value.faulted || sequence != value.next_sequence ||
            sequence == std::numeric_limits<std::uint64_t>::max() || expected != value.tick)
            reject("Physics operation is stale, expired, out of sequence or faulted; reconcile "
                   "status");
        std::optional<AuthoredEntityId> entity;
        std::optional<PlayPass> pass;
        if (op == "remove") {
            fields(parameters, {"op", "session_id", "sequence", "expected_tick", "entity_id"});
            entity.emplace(id(required(parameters, "entity_id")));
            if (value.timing.running)
                reject("Pause before removing a runtime body");
        } else {
            pass = value.plan(op, parameters, ticks);
        }
        auto input = value.actions;
        if (pass)
            prepare_input(input, parameters, *pass);
        Operation operation{
            value.session,
            sequence,
            parameters,
            value.tick,
            {},
            {},
            Error{ErrorCode::execution_failed,
                  "Physics operation completion was interrupted; stop and reconcile",
                  {.operation = "authoring.physics"}}};
        std::size_t capacity = entity ? 1 : pass->steps;
        if (op == "poll" && pass->running && !pass->blocked)
            capacity = maximum_ticks;
        // Reserve before admission and reuse the expired receipt's storage
        // across display frames, including polls that execute no ticks.
        const auto event_limit = capacity * maximum_events_per_tick;
        if (last_operation && last_operation->events.capacity() >= event_limit) {
            operation.events.swap(last_operation->events);
            operation.events.clear();
        } else {
            operation.events.reserve(event_limit);
        }
        last_operation.emplace(std::move(operation));
        value.actions = std::move(input);
        ++value.next_sequence;
        changed = true;
        bool native_changed = false;
        try {
            // Preserve consumed native observations even if an already-invoked
            // callback faults. Exact operation replay must not dispatch twice.
            const auto deliver_contacts = [&] {
                auto report = take(value.scripts->dispatch_contacts(
                    value.loaded->scene(), *value.world, maximum_events_per_tick));
                last_operation->events.insert(last_operation->events.end(), report.events.begin(),
                                              report.events.end());
                if (report.error)
                    throw Failure{std::move(*report.error)};
            };
            if (entity) {
                const auto found = value.bodies.find(*entity);
                if (found == value.bodies.end())
                    reject("Entity has no active runtime RigidBody", ErrorCode::invalid_id);
                take(value.world->remove_body(value.loaded->scene(), found->second));
                native_changed = true;
                value.bodies.erase(found);
                deliver_contacts();
            } else {
                last_operation->report =
                    value.advance(*pass, [&](std::uint64_t tick) -> Result<void> {
                        try {
                            if (tick != value.tick)
                                reject("Offline schedule and runtime tick differ",
                                       ErrorCode::execution_failed);
                            auto& scene = value.loaded->scene();
                            take(value.scripts->update(scene, *value.world, script_delta));
                            const auto frame = take(value.actions.inject(tick));
                            take(value.scripts->fixed_update(scene, *value.world, frame,
                                                             script_delta));
                            take(value.world->step(scene));
                            // Contact delivery can fail after the native tick committed.
                            last_operation->tick = ++value.tick;
                            ++last_operation->executed;
                            deliver_contacts();
                            return {};
                        } catch (Failure& failure) {
                            return std::move(failure.error);
                        }
                    });
            }
            last_operation->error.reset();
        } catch (Failure& failure) {
            last_operation->error = std::move(failure.error);
            const auto state = value.world->stats();
            value.faulted = pass.has_value() || native_changed || !state || state.value().faulted;
        } catch (...) {
            value.faulted = true;
        }
        auto logs = value.scripts->take_logs();
        if (!logs) {
            value.faulted = true;
            last_operation->error = std::move(logs).error();
        } else {
            last_operation->script_logs = std::move(logs).value();
        }
        if (value.faulted) {
            value.timing.running = false;
            value.timing.alpha = 1;
        }
        last_operation->timing = value.timing;
        last_operation->faulted = value.faulted;
        return operation_json();
    }
    Json query(const Json& parameters) {
        fields(parameters, {"op", "session_id", "expected_tick", "expected_sequence", "offset",
                            "limit", "bodies_only"});
        auto& value = current(parameters);
        if (decimal(required(parameters, "expected_tick")) != value.tick)
            reject("Physics query tick is stale");
        bool bodies_only = false;
        if (parameters.contains("bodies_only")) {
            if (!parameters.at("bodies_only").is_boolean())
                reject("bodies_only must be a boolean", ErrorCode::invalid_argument);
            bodies_only = parameters.at("bodies_only").get<bool>();
        }
        if (bodies_only || parameters.contains("expected_sequence")) {
            if (decimal(required(parameters, "expected_sequence")) != value.next_sequence)
                reject("Physics query operation sequence is stale");
        }
        std::vector<AuthoredEntityId> bodies;
        if (bodies_only) {
            bodies.reserve(value.bodies.size());
            for (const auto& [entity, unused] : value.bodies) {
                (void)unused;
                bodies.push_back(entity);
            }
        }
        const auto& selected_entities = bodies_only ? bodies : value.entities;
        const auto offset = parameters.contains("offset")
                                ? index(parameters.at("offset"), selected_entities.size())
                                : 0;
        const auto limit = parameters.contains("limit") ? index(parameters.at("limit"), 128) : 64;
        if (limit == 0)
            reject("Physics query limit must be 1..128", ErrorCode::invalid_argument);
        const auto end = std::min(selected_entities.size(), offset + limit);
        Json entities = Json::array();
        auto& scene = value.loaded->scene();
        const SceneQueryFields selected{true, true, true, true, true, true};
        for (auto position = offset; position < end; ++position) {
            const auto entity_id = selected_entities[position];
            const auto handle = take(scene.find(entity_id));
            const auto page = take(scene.inspect_entity(handle, selected));
            auto encoded = take(authoring_wire::page_json(scene, page, selected));
            auto row = std::move(encoded.at("entities").at(0));
            if (bodies_only) {
                const auto found = value.bodies.find(entity_id);
                if (found == value.bodies.end())
                    reject("Physics body inventory changed during observation");
                const auto body = take(value.world->body_state(scene, found->second));
                Json velocity = nullptr;
                if (body.motion == BodyMotion::dynamic_body) {
                    const auto observed = take(value.world->velocity(scene, found->second));
                    velocity = {{"linear", vector_json(observed.linear)},
                                {"angular", vector_json(observed.angular)}};
                }
                row["physics_body"] = {
                    {"pose", transform_json(body.pose)},
                    {"collider_half_extents", vector_json(body.collider_half_extents)},
                    {"velocity", std::move(velocity)}};
            }
            entities.push_back(std::move(row));
        }
        return {{"session_id", value.session.to_string()},
                {"tick", std::to_string(value.tick)},
                {"next_sequence", std::to_string(value.next_sequence)},
                {"entities", std::move(entities)},
                {"next_offset", end < selected_entities.size() ? Json(end) : Json(nullptr)},
                {"complete", end == selected_entities.size()}};
    }
    Json spatial_query(const Json& parameters, std::string_view op) {
        if (op == "raycast")
            fields(parameters,
                   {"op", "session_id", "expected_tick", "expected_sequence", "from", "to", "layer",
                    "mask", "include_triggers", "ignore_entity_id", "max_hits"});
        else if (op == "overlap_sphere")
            fields(parameters,
                   {"op", "session_id", "expected_tick", "expected_sequence", "center", "radius",
                    "layer", "mask", "include_triggers", "ignore_entity_id", "max_hits"});
        else
            fields(parameters, {"op", "session_id", "expected_tick", "expected_sequence", "center",
                                "half_extents", "layer", "mask", "include_triggers",
                                "ignore_entity_id", "max_hits"});
        auto& value = current(parameters);
        if (decimal(required(parameters, "expected_tick")) != value.tick ||
            decimal(required(parameters, "expected_sequence")) != value.next_sequence)
            reject("Physics query tick or operation sequence is stale");
        PhysicsQueryFilter filter;
        filter.layer = static_cast<std::uint32_t>(index(required(parameters, "layer"), 15));
        filter.mask = static_cast<std::uint32_t>(index(required(parameters, "mask"), 65535));
        const auto& triggers = required(parameters, "include_triggers");
        if (!triggers.is_boolean())
            reject("include_triggers must be a boolean", ErrorCode::invalid_argument);
        filter.include_triggers = triggers.get<bool>();
        if (parameters.contains("ignore_entity_id")) {
            const auto ignored =
                value.bodies.find(AuthoredEntityId{id(parameters.at("ignore_entity_id"))});
            if (ignored == value.bodies.end())
                reject("Ignored entity has no active physics body", ErrorCode::invalid_id);
            filter.ignore = ignored->second;
        }
        const auto maximum =
            parameters.contains("max_hits") ? index(parameters.at("max_hits"), 128) : 64;
        if (maximum == 0)
            reject("Physics hit limit must be 1..128", ErrorCode::invalid_argument);
        auto& scene = value.loaded->scene();
        Json hits = Json::array();
        if (op == "raycast") {
            const auto result =
                take(value.world->raycast(scene, vector3(required(parameters, "from")),
                                          vector3(required(parameters, "to")), filter, maximum));
            for (const auto& hit : result.hits)
                hits.push_back(
                    {{"entity_id",
                      std::get<AuthoredEntityId>(hit.entity.identity).value().to_string()},
                     {"is_trigger", hit.is_trigger},
                     {"fraction", hit.fraction},
                     {"position", vector_json(hit.position)},
                     {"normal", hit.normal ? vector_json(*hit.normal) : Json(nullptr)}});
        } else {
            const auto center = vector3(required(parameters, "center"));
            const auto result =
                op == "overlap_sphere"
                    ? take(value.world->overlap_sphere(
                          scene, center, scalar(required(parameters, "radius")), filter, maximum))
                    : take(value.world->overlap_box(scene, center,
                                                    vector3(required(parameters, "half_extents")),
                                                    filter, maximum));
            for (const auto& hit : result.hits)
                hits.push_back(
                    {{"entity_id",
                      std::get<AuthoredEntityId>(hit.entity.identity).value().to_string()},
                     {"is_trigger", hit.is_trigger}});
        }
        return {{"session_id", value.session.to_string()},
                {"tick", std::to_string(value.tick)},
                {"next_sequence", std::to_string(value.next_sequence)},
                {"hits", std::move(hits)}};
    }
};

AuthoringPhysics::AuthoringPhysics() : impl_(std::make_unique<Impl>()) {}
AuthoringPhysics::~AuthoringPhysics() = default;
bool AuthoringPhysics::active() const noexcept {
    return impl_->runtime != nullptr;
}
bool AuthoringPhysics::replays_start(const Json& parameters) const {
    return impl_->last_start_input && *impl_->last_start_input == parameters;
}
Result<Json> AuthoringPhysics::dispatch(
    const Json& parameters, const AuthoredScene& owner, AuthoringAssets& assets, bool& changed,
    const std::function<Result<void>()>& validate_source,
    const std::function<Result<std::vector<ScriptSourceSnapshot>>(Scene&)>& capture_scripts,
    const std::function<Result<void>()>& validate_scripts) {
    try {
        if (!parameters.is_object() || !parameters.contains("op") ||
            !parameters.at("op").is_string())
            reject("scene.physics requires a tagged operation", ErrorCode::invalid_argument);
        const auto& op = parameters.at("op").get_ref<const std::string&>();
        if (op == "status") {
            fields(parameters, {"op"});
            return impl_->status(owner);
        }
        if (op == "start")
            return impl_->start(parameters, owner, assets, changed, validate_source,
                                capture_scripts, validate_scripts);
        if (op == "step" || op == "remove" || op == "poll" || op == "pause" || op == "resume" ||
            op == "single_step")
            return impl_->execute(parameters, op, changed);
        if (op == "query")
            return impl_->query(parameters);
        if (op == "raycast" || op == "overlap_sphere" || op == "overlap_box")
            return impl_->spatial_query(parameters, op);
        if (op == "stop") {
            fields(parameters, {"op", "session_id"});
            const auto session = id(required(parameters, "session_id"));
            if (!impl_->runtime && impl_->last_stop && impl_->last_stop->session == session) {
                changed = true;
                return impl_->last_stop->receipt();
            }
            auto& current = impl_->current(parameters);
            auto& stopped =
                impl_->last_stop.emplace(StoppedPlay{session, current.revision(), current.tick});
            changed = true;
            current.discard(stopped.teardown);
            impl_->runtime.reset();
            return stopped.receipt();
        }
        reject("Unknown scene.physics operation", ErrorCode::invalid_argument);
    } catch (Failure& failure) {
        return std::move(failure.error);
    } catch (AuthoringAssetFailure& failure) {
        return std::move(failure.error);
    } catch (...) {
        return Error{ErrorCode::execution_failed,
                     "Cannot complete physics preview operation; reconcile retained status",
                     {.operation = "authoring.physics"}};
    }
}

Result<RenderScene> AuthoringPhysics::snapshot(const AuthoringViewportRequest& request,
                                               const AuthoredScene& owner) const {
    try {
        if (!impl_->runtime || !request.physics_session ||
            *request.physics_session != impl_->runtime->session)
            reject("Viewport physics session is no longer active");
        const auto& value = *impl_->runtime;
        if (request.transform_preview || request.expected_revision != value.source ||
            take(owner.status()).revision != value.source || request.camera != value.camera ||
            request.target != value.target)
            reject("Viewport request does not match its frozen physics source");
        if (value.faulted)
            reject("Physics preview is faulted; stop and reconcile");
        const auto& scene = value.loaded->scene();
        const auto state = take(scene.stats());
        auto poses = take(value.world->render_poses(scene, request.physics_alpha));
        return extract_render_scene(
            scene, *value.loaded->assets(),
            {take(scene.find(value.camera)),
             {state.instance, state.revision},
             request.viewport,
             {request.local_origin, request.origin_generation, value.loaded->world_origin()},
             true,
             request.view_camera,
             std::nullopt,
             std::move(poses)});
    } catch (Failure& failure) {
        return std::move(failure.error);
    } catch (...) {
        return Error{ErrorCode::execution_failed,
                     "Cannot extract physics preview",
                     {.operation = "authoring.physics.snapshot"}};
    }
}

Json AuthoringPhysics::method_schema() {
    const Json decimal{{"type", "string"},
                       {"pattern", "^(0|[1-9][0-9]{0,19})$"},
                       {"maximum_decimal", "18446744073709551615"}};
    const Json uuid{{"type", "string"}, {"format", "uuid"}};
    const auto object = [](Json properties, Json required) {
        return Json{{"type", "object"},
                    {"additionalProperties", false},
                    {"properties", std::move(properties)},
                    {"required", std::move(required)}};
    };
    const auto operation = [&](const char* op, Json properties, Json required) {
        properties["op"] = {{"const", op}};
        required.push_back("op");
        return object(std::move(properties), std::move(required));
    };
    const Json revision = object({{"scene_instance", decimal}, {"revision", decimal}},
                                 {"scene_instance", "revision"});
    const Json vector3_schema{
        {"type", "array"}, {"minItems", 3}, {"maxItems", 3}, {"items", {{"type", "number"}}}};
    Json time_ns = decimal;
    time_ns["maximum_decimal"] = std::to_string(MonotonicTime::max().count());
    const Json action_name{{"type", "string"}, {"pattern", "^[A-Za-z0-9_.-]{1,64}$"}};
    const Json action_names{{"type", "array"},
                            {"minItems", 1},
                            {"maxItems", maximum_input_actions},
                            {"uniqueItems", true},
                            {"items", action_name}};
    const Json input{
        {"type", "array"},
        {"maxItems", maximum_action_events},
        {"items", object({{"action", action_name},
                          {"edge", {{"enum", {"press", "release", "repeat", "hold"}}}}},
                         {"action", "edge"})}};
    Json variants = Json::array();
    variants.push_back(operation("status", Json::object(), Json::array()));
    variants.push_back(operation(
        "start",
        {{"now_ns", time_ns},
         {"action_names", action_names},
         {"owner_scope", uuid},
         {"expected_generation", decimal},
         {"expected_revision", revision},
         {"camera", uuid},
         {"target",
          object({{"id", {{"type", "string"}}}, {"side", {{"const", "client"}}}}, {"id", "side"})}},
        {"owner_scope", "expected_generation", "expected_revision", "camera", "target"}));
    variants.push_back(
        operation("step",
                  {{"session_id", uuid},
                   {"sequence", decimal},
                   {"expected_tick", decimal},
                   {"input", input},
                   {"ticks", {{"type", "integer"}, {"minimum", 1}, {"maximum", maximum_ticks}}}},
                  {"session_id", "sequence", "expected_tick", "ticks"}));
    for (const auto* op : {"pause", "resume", "single_step", "poll"}) {
        Json properties{{"session_id", uuid},
                        {"sequence", decimal},
                        {"expected_tick", decimal},
                        {"now_ns", time_ns}};
        Json required{"session_id", "sequence", "expected_tick", "now_ns"};
        if (std::string_view{op} == "poll" || std::string_view{op} == "single_step")
            properties["input"] = input;
        if (std::string_view{op} == "poll") {
            properties["cancel_input"] = {{"type", "boolean"}};
            properties["blocked"] = {{"type", "boolean"}};
            required.push_back("blocked");
        }
        variants.push_back(operation(op, std::move(properties), std::move(required)));
    }
    variants.push_back(operation("remove",
                                 {{"session_id", uuid},
                                  {"sequence", decimal},
                                  {"expected_tick", decimal},
                                  {"entity_id", uuid}},
                                 {"session_id", "sequence", "expected_tick", "entity_id"}));
    variants.push_back(
        operation("query",
                  {{"session_id", uuid},
                   {"expected_tick", decimal},
                   {"expected_sequence", decimal},
                   {"bodies_only", {{"type", "boolean"}}},
                   {"offset", {{"type", "integer"}, {"minimum", 0}, {"maximum", 4096}}},
                   {"limit", {{"type", "integer"}, {"minimum", 1}, {"maximum", 128}}}},
                  {"session_id", "expected_tick"}));
    variants.back()["allOf"] = Json::array(
        {{{"if",
           {{"properties", {{"bodies_only", {{"const", true}}}}}, {"required", {"bodies_only"}}}},
          {"then", {{"required", {"expected_sequence"}}}}}});
    const auto spatial = [&](const char* name, Json geometry, Json required_geometry) {
        geometry["session_id"] = uuid;
        geometry["expected_tick"] = decimal;
        geometry["expected_sequence"] = decimal;
        geometry["layer"] = {{"type", "integer"}, {"minimum", 0}, {"maximum", 15}};
        geometry["mask"] = {{"type", "integer"}, {"minimum", 0}, {"maximum", 65535}};
        geometry["include_triggers"] = {{"type", "boolean"}};
        geometry["ignore_entity_id"] = uuid;
        geometry["max_hits"] = {{"type", "integer"}, {"minimum", 1}, {"maximum", 128}};
        for (const auto* field : {"session_id", "expected_tick", "expected_sequence", "layer",
                                  "mask", "include_triggers"})
            required_geometry.push_back(field);
        variants.push_back(operation(name, std::move(geometry), std::move(required_geometry)));
    };
    spatial("raycast", {{"from", vector3_schema}, {"to", vector3_schema}}, {"from", "to"});
    spatial("overlap_sphere", {{"center", vector3_schema}, {"radius", {{"type", "number"}}}},
            {"center", "radius"});
    spatial("overlap_box", {{"center", vector3_schema}, {"half_extents", vector3_schema}},
            {"center", "half_extents"});
    variants.push_back(operation("stop", {{"session_id", uuid}}, {"session_id"}));
    const auto timing = object({{"now_ns", time_ns},
                                {"running", {{"type", "boolean"}}},
                                {"blocked", {{"type", "boolean"}}},
                                {"alpha", {{"type", "number"}, {"minimum", 0}, {"maximum", 1}}}},
                               {"now_ns", "running", "blocked", "alpha"});
    return {
        {"name", "scene.physics"},
        {"execution_context", "cpu_owner_thread"},
        {"requires_open_project", true},
        {"requires_project_root", false},
        {"offline_play",
         {{"completion", "synchronous"},
          {"start_with_now_ns", "running"},
          {"start_without_now_ns", "paused"},
          {"step_hz", 60},
          {"default_action_names", default_play_actions},
          {"input",
           "Ordered changes reach the next fixed tick. Supply input on a running "
           "unblocked poll or explicit step. Pause, block or cancel_input:true "
           "discards pending changes and releases held actions. Read shark.input.action(name) "
           "in on_fixed_update."},
          {"recovery", "Replay identical parameters in the same project owner. Check status for "
                       "current state. Stop a faulted session before starting again."}}},
        {"params", {{"oneOf", std::move(variants)}}},
        {"result",
         {{"type", "object"},
          {"properties",
           {{"play_state", {{"enum", {"edit", "running", "blocked", "paused", "faulted"}}}},
            {"available_controls",
             {{"type", "array"},
              {"uniqueItems", true},
              {"items",
               {{"enum",
                 {"start", "poll", "pause", "resume", "single_step", "step", "remove", "stop"}}}}}},
            {"completed", {{"const", true}}},
            {"success", {{"type", "boolean"}}},
            {"action_names",
             {{"type", "array"},
              {"items", action_name},
              {"maxItems", maximum_input_actions},
              {"uniqueItems", true}}},
            {"active", {{"type", "boolean"}}},
            {"faulted", {{"type", "boolean"}}},
            {"session_id", {{"type", {"string", "null"}}, {"format", "uuid"}}},
            {"owner_scope", uuid},
            {"generation", decimal},
            {"tick", decimal},
            {"sequence", decimal},
            {"next_sequence", decimal},
            {"error", {{"type", {"object", "null"}}}},
            {"last_start", {{"type", {"object", "null"}}}},
            {"last_operation", {{"type", {"object", "null"}}}},
            {"last_stop", {{"type", {"object", "null"}}}},
            {"script_error_count", {{"type", "integer"}, {"minimum", 0}}},
            {"timing", {{"oneOf", Json::array({timing, Json{{"type", "null"}}})}}},
            {"op", {{"type", "string"}}},
            {"executed", {{"type", "integer"}, {"minimum", 0}, {"maximum", maximum_ticks}}},
            {"discarded", {{"type", {"integer", "null"}}, {"minimum", 0}}},
            {"clamped_delta", {{"type", {"boolean", "null"}}}},
            {"runtime_revision", {{"oneOf", Json::array({revision, Json{{"type", "null"}}})}}},
            {"scripts",
             {{"type", "integer"}, {"minimum", 0}, {"maximum", ScriptRuntimeConfig{}.max_scripts}}},
            {"teardown", object({{"scripts_closed", {{"type", "boolean"}}},
                                 {"physics_closed", {{"type", "boolean"}}},
                                 {"scene_closed", {{"type", "boolean"}}},
                                 {"error", {{"type", {"object", "null"}}}}},
                                {"scripts_closed", "physics_closed", "scene_closed", "error"})},
            {"script_logs",
             {{"type", "array"},
              {"maxItems", script_runtime_maximum_logs},
              {"items",
               object(
                   {{"entity_id", uuid},
                    {"phase",
                     {{"enum", {"load", "init", "update", "fixed_update", "contact", "destroy"}}}},
                    {"tick", decimal},
                    {"message",
                     {{"type", "string"},
                      {"maximum_utf8_bytes", script_runtime_maximum_log_message_bytes}}}},
                   {"entity_id", "phase", "tick", "message"})}}},
            {"script_errors", {{"type", "array"}, {"items", {{"type", "object"}}}}},
            {"script_discarded",
             {{"type", "integer"},
              {"minimum", 0},
              {"maximum", script_runtime_maximum_scripts}}}}}}},
        {"example",
         {{"jsonrpc", "2.0"},
          {"protocol_version", 1},
          {"id", "example"},
          {"method", "scene.physics"},
          {"params", {{"op", "status"}}}}}};
}
} // namespace shark::tools
