#include "../editor/physics_panel.hpp"
#include "../editor/scene_panel.hpp"
#include "../editor/script_panel.hpp"

#include <shark/prepared_assets.hpp>
#include <shark/tools/project_files.hpp>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace {
using namespace shark;
using namespace shark::editor;
using namespace shark::tools;
using namespace std::chrono_literals;
using Json = nlohmann::json;

template <typename T> T take(Result<T> result) {
    if (!result) {
        INFO(result.error().message);
        INFO(result.error().context.operation);
    }
    REQUIRE(result);
    return std::move(result).value();
}
void accepted(Result<void> result) {
    if (!result)
        INFO(result.error().message);
    REQUIRE(result);
}
StableId stable(std::uint32_t number) {
    const auto suffix = std::to_string(number);
    return take(StableId::parse("18e00000-0000-4000-8000-" + std::string(12 - suffix.size(), '0') +
                                suffix));
}
AuthoredEntityId entity(std::uint32_t number) {
    return AuthoredEntityId{stable(number)};
}
Json call(ProjectSession& owner, std::string_view method, Json params = Json::object()) {
    auto reply = take(owner.request(method, params.dump()));
    INFO(reply.json);
    REQUIRE_FALSE(reply.failed);
    return Json::parse(reply.json).at("result");
}
std::string read(const std::filesystem::path& path) {
    std::ifstream input{path, std::ios::binary};
    REQUIRE(input);
    return {std::istreambuf_iterator<char>{input}, std::istreambuf_iterator<char>{}};
}
class Fixture final {
  public:
    explicit Fixture(std::string_view source = {}) {
        root = std::filesystem::temp_directory_path() /
               ("shark-editor-physics-" + take(generate_stable_id()).to_string());
        REQUIRE(std::filesystem::create_directory(root));
        REQUIRE(std::filesystem::create_directory(root / "scripts"));
        auto files = take(ProjectFiles::open(root));
        ProjectDocument project{
            ProjectId{stable(9001)},
            WorldId{stable(9002)},
            {"Physics preview"},
            SceneId{stable(9003)},
            {{SceneId{stable(9003)}, take(ProjectPath::parse("Scene.sharkscene"))}}};
        SceneDocument scene{project.project, project.startup_scene, {}, {}};
        SourceEntity camera{entity(1), {}, {"Camera"}};
        camera.transform.translation = {0, 2, 10};
        camera.camera = Camera{CameraProjection::orthographic, 1, 20, 0.1, 100};
        scene.entities.push_back(camera);
        SourceEntity actor{entity(2), {}, {"Actor"}};
        actor.transform.translation = {0, 2, 0};
        actor.mesh_renderer = MeshRenderer{builtin_cube_asset_id()};
        actor.rigid_body = RigidBody{};
        actor.rigid_body->motion = BodyMotion::dynamic_body;
        if (!source.empty()) {
            actor.script = Script{"scripts/main.lua", true};
            static_cast<void>(
                take(files->write_text(take(ProjectPath::parse("scripts/main.lua")), source, {})));
        }
        scene.entities.push_back(actor);
        SourceEntity sensor{entity(3), {}, {"Sensor"}};
        sensor.transform.translation = {0, 2, 0};
        sensor.rigid_body = RigidBody{};
        sensor.rigid_body->half_extents = {4, 4, 4};
        sensor.rigid_body->is_trigger = true;
        scene.entities.push_back(sensor);
        static_cast<void>(take(files->write_scene(project, scene, {})));
        static_cast<void>(take(
            files->write_project(take(ProjectPath::parse("Project.sharkproject")), project, {})));
        files.reset();
        session = take(ProjectSession::create(root, "Project.sharkproject"));
    }
    ~Fixture() {
        session.reset();
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
    }
    std::filesystem::path root;
    std::unique_ptr<ProjectSession> session;
};
} // namespace

TEST_CASE("Physics inspector uses the preview owner and invalidates query observations",
          "[editor-physics]") {
    Fixture fixture;
    auto& session = *fixture.session;
    PhysicsPanel preview{session};
    accepted(preview.start(entity(1), session.state().revision, "physics-test", 0ns));
    const auto source = session.state();
    const auto bodies = take(preview.debug_bodies());
    REQUIRE(bodies.size() == 2);
    CHECK((bodies[0].pose.translation == math::Vec3{0, 2, 0}));
    CHECK(bodies[0].settings.motion == BodyMotion::dynamic_body);
    CHECK(bodies[1].settings.is_trigger);
    REQUIRE(preview.body_details().size() == 2);
    CHECK(preview.body_details()[0].find(entity(2).value().to_string()) != std::string::npos);
    CHECK(preview.body_details()[0].find("dynamic box") != std::string::npos);
    CHECK(preview.body_details()[0].find("rotation xyzw") != std::string::npos);
    CHECK(preview.body_details()[0].find("linear velocity") != std::string::npos);
    CHECK(preview.body_details()[1].find("[trigger]") != std::string::npos);
    CHECK(preview.body_details()[1].find("velocity unavailable") != std::string::npos);
    PhysicsDebugQuery query{};
    query.kind = PhysicsDebugQueryKind::raycast;
    query.first = {0, 2, 10};
    query.second = {0, 2, -10};
    CHECK_FALSE(preview.inspect_query(query, 0, 65535, true));
    accepted(preview.pause(true, 0ns));
    accepted(preview.inspect_query(query, 0, 65535, true));
    accepted(preview.poll(1ns, false));
    REQUIRE(preview.debug_query());
    CHECK(preview.query_details().size() == 2);
    CHECK(preview.debug_query()->hit_positions.size() == 2);
    CHECK(preview.query_details()[0].find("fraction") != std::string::npos);
    CHECK(preview.query_details()[0].find("position") != std::string::npos);
    CHECK(preview.query_details()[0].find("normal") != std::string::npos);
    accepted(preview.inspect_query(query, 0, 65535, true, entity(2), 1));
    CHECK(preview.query_details().size() == 1);
    CHECK(preview.query_details()[0].find(entity(3).value().to_string()) != std::string::npos);
    CHECK_FALSE(preview.inspect_query(query, 0, 65535, true, {}, 1));
    CHECK_FALSE(preview.debug_query());
    accepted(preview.inspect_query(query, 0, 65535, true));
    accepted(preview.step(1ns));
    CHECK_FALSE(preview.debug_query());
    CHECK(preview.query_details().empty());
    CHECK(preview.body_details().empty());
    query.kind = PhysicsDebugQueryKind::overlap_sphere;
    query.first = {0, 2, 0};
    query.radius = 1;
    accepted(preview.inspect_query(query, 0, 65535, true));
    CHECK(preview.query_details().size() == 2);
    accepted(preview.remove(entity(2)));
    CHECK_FALSE(preview.debug_query());
    CHECK(take(preview.debug_bodies()).size() == 1);
    CHECK(session.state().revision == source.revision);
    accepted(preview.stop());
    CHECK(preview.body_details().empty());
    CHECK_FALSE(preview.debug_bodies());
}

TEST_CASE("Offline play rebuilds scripts and bodies without changing authored history",
          "[editor-physics]") {
    Fixture fixture{R"lua(
        local ticks = 0
        function on_init() shark.log.info(shark.entity.name()) end
        function on_fixed_update() ticks = ticks + 1 end
        function on_destroy() shark.log.info("ticks=" .. ticks) end
    )lua"};
    auto& session = *fixture.session;
    ScenePanel source{session};
    accepted(source.refresh());
    accepted(source.select(entity(2)));
    auto draft = take(source.inspect(entity(2), source.revision()));
    draft.name.value = "Unsaved actor";
    static_cast<void>(take(source.apply_components(draft)));
    const auto before = session.state();
    const auto history = call(session, "scene.history");
    const auto ledger = call(session, "scene.mutation_status");
    const auto bytes = read(fixture.root / "Scene.sharkscene");
    PhysicsPanel preview{session};
    accepted(preview.start(entity(1), before.revision, "physics-test", 0ns));
    REQUIRE(preview.state().active);
    REQUIRE(preview.state().session_id);
    const auto first_id = *preview.state().session_id;
    REQUIRE(preview.script_details().size() == 1);
    CHECK(preview.script_details().front().ends_with("Unsaved actor"));
    accepted(preview.pause(true, 0ns));
    accepted(preview.step(1ns));
    CHECK(preview.state().tick == 1);
    CHECK(preview.state().events == 1);
    AuthoringViewportRequest request{
        entity(1), before.revision, {160, 120}, {}, 1, {"physics-test", AssetAudience::client}};
    request.physics_session = first_id;
    auto snapshot = take(session.viewport_snapshot(request));
    REQUIRE(snapshot.physics_tick());
    CHECK(*snapshot.physics_tick() == 1);
    CHECK(snapshot.revision().scene_instance != before.revision.scene_instance);
    REQUIRE(snapshot.records().size() == 1);
    CHECK(snapshot.records()[0].world_matrix[3].y < 2);
    CHECK(session.state() == before);
    CHECK(call(session, "scene.history") == history);
    CHECK(call(session, "scene.mutation_status") == ledger);
    CHECK(read(fixture.root / "Scene.sharkscene") == bytes);
    CHECK(take(source.inspect(entity(2), source.revision())).transform.translation.y == 2);
    // Runtime detach preserves visual geometry and emits its final exit, while
    // the source body remains available when editing resumes.
    accepted(preview.remove(entity(2)));
    CHECK(preview.state().events == 1);
    CHECK(take(source.inspect(entity(2), source.revision())).rigid_body.has_value());
    accepted(preview.stop());
    CHECK_FALSE(preview.state().active);
    CHECK_FALSE(session.viewport_snapshot(request));
    REQUIRE(preview.script_details().size() == 2);
    CHECK(preview.script_details().back().ends_with("ticks=1"));
    CHECK(snapshot.records()[0].asset);
    CHECK(session.state() == before);
    CHECK(call(session, "scene.history") == history);
    accepted(preview.start(entity(1), before.revision, "physics-test", 2ns));
    REQUIRE(preview.state().session_id);
    CHECK(*preview.state().session_id != first_id);
    CHECK(preview.state().tick == 0);
    CHECK_FALSE(session.viewport_snapshot(request));
    request.physics_session = preview.state().session_id;
    const auto fresh = take(session.viewport_snapshot(request));
    CHECK(fresh.revision().scene_instance != snapshot.revision().scene_instance);
    REQUIRE(fresh.records().size() == 1);
    CHECK(fresh.records()[0].world_matrix[3].y == 2);
    CHECK(snapshot.records()[0].world_matrix[3].y < 2);
    REQUIRE(preview.script_details().size() == 1);
    CHECK(take(preview.debug_bodies()).size() == 2);
    accepted(preview.pause(true, 2ns));
    accepted(preview.step(3ns));
    CHECK(preview.state().events == 1);
    accepted(preview.stop());
    REQUIRE(preview.script_details().size() == 2);
    CHECK(preview.script_details().back().ends_with("ticks=1"));
    CHECK(session.state() == before);
    CHECK(call(session, "scene.history") == history);
    CHECK(call(session, "scene.mutation_status") == ledger);
    CHECK(read(fixture.root / "Scene.sharkscene") == bytes);
    draft = take(source.inspect(entity(2), source.revision()));
    draft.name.value = "Editing resumed";
    CHECK(take(source.apply_components(draft)).changed);
}

TEST_CASE("Editor follows the shared offline play controls", "[editor-physics]") {
    Fixture fixture;
    auto& session = *fixture.session;
    PhysicsPanel play{session};
    const auto steps = Json::parse(read("tests/fixtures/play_controls.json"));
    REQUIRE(steps.size() == 9);
    for (const auto& row : steps) {
        INFO(row.dump());
        const auto op = row.at("op").get<std::string>();
        const auto now = std::chrono::milliseconds{row.value("ms", 0)};
        if (op == "start")
            accepted(play.start(entity(1), session.state().revision, "play-controls", now));
        else if (op == "poll")
            accepted(play.poll(now, row.value("blocked", false)));
        else if (op == "pause" || op == "resume")
            accepted(play.pause(op == "pause", now));
        else if (op == "single_step")
            accepted(play.step(now));
        else if (op == "stop")
            accepted(play.stop());
        else
            FAIL("Unknown play control");
        const auto& state = play.state();
        REQUIRE(state.last);
        CHECK(state.last->success);
        CHECK(state.last->operation == op);
        CHECK(state.mode() == row.at("state").get<std::string>());
        CHECK(state.last->tick == row.at("tick"));
        CHECK(state.last->executed == row.at("executed"));
        CHECK(state.next_sequence == row.at("next"));
        CHECK(state.tick == (state.active ? state.last->tick : 0));
    }
}

TEST_CASE("Lost play replies recover once and stay quiescent until resolved", "[editor-physics]") {
    Fixture fixture{R"lua(
        function on_fixed_update()
            local jump = shark.input.action("jump")
            assert(jump.pressed and jump.held and not jump.released)
            shark.log.info("jumped")
        end
        function on_destroy() error("shutdown diagnostic") end
    )lua"};
    auto& session = *fixture.session;
    std::string drop = "start";
    PhysicsPanel play{
        session,
        [&](ProjectSession& owner, std::string_view parameters) -> Result<AuthoringProtocolReply> {
            auto reply = owner.request("scene.physics", parameters);
            if (Json::parse(parameters).at("op").get<std::string>() == drop) {
                drop.clear();
                return Error{ErrorCode::io_failure, "Lost play reply"};
            }
            return reply;
        }};
    REQUIRE_FALSE(play.start(entity(1), session.state().revision, "play-recovery", 0ns));
    REQUIRE(play.state().uncertain);
    accepted(play.reconcile(10s));
    CHECK(play.state().mode() == "paused");
    CHECK(play.state().tick == 0);
    drop = "single_step";
    std::string key = "jump";
    REQUIRE_FALSE(play.step(11s, std::array{ActionEvent{key, ActionEdge::press}}));
    key.assign("unused");
    CHECK(play.state().mode() == "uncertain");
    accepted(play.poll(12s, false));
    CHECK_FALSE(play.step(13s));
    accepted(play.reconcile(14s));
    CHECK(play.state().tick == 1);
    REQUIRE(play.script_details().size() == 1);
    CHECK(play.script_details().front().ends_with("jumped"));
    drop = "stop";
    REQUIRE_FALSE(play.stop());
    CHECK(play.state().uncertain);
    accepted(play.poll(15s, false));
    CHECK(call(session, "scene.physics", {{"op", "status"}}).at("play_state") == "edit");
    accepted(play.reconcile(16s));
    REQUIRE(play.state().last);
    CHECK(play.state().last->script_errors == 1);
    CHECK(play.state().last->tick == 1);
    CHECK(play.script_details().size() == 2);
    CHECK(play.state().mode() == "edit");
    CHECK_FALSE(play.reconcile(17s));
}

TEST_CASE("Physics controls reuse offline pause bounded catch-up and project teardown",
          "[editor-physics]") {
    Fixture fixture;
    auto& session = *fixture.session;
    PhysicsPanel preview{session};
    accepted(preview.start(entity(1), session.state().revision, "physics-test", 0ns));
    accepted(preview.poll(20ms, false));
    CHECK(preview.state().tick == 1);
    accepted(preview.poll(40ms, true));
    const auto paused_tick = preview.state().tick;
    accepted(preview.poll(10s, true));
    CHECK(preview.state().tick == paused_tick);
    accepted(preview.poll(11s, false));
    CHECK(preview.state().tick == paused_tick);
    CHECK(preview.state().alpha == 1);
    accepted(preview.poll(11020ms, false));
    CHECK(preview.state().tick == paused_tick + 1);
    accepted(preview.poll(12s, false));
    CHECK(preview.state().tick == paused_tick + 9);
    const auto status = [&] { return call(session, "scene.physics", {{"op", "status"}}); };
    const auto catch_up = status().at("last_operation");
    CHECK(catch_up.at("executed") == 8);
    CHECK(catch_up.at("discarded") == 7);
    CHECK(catch_up.at("clamped_delta") == true);
    accepted(preview.pause(true, 12s));
    CHECK_FALSE(status().at("timing").at("running").get<bool>());
    accepted(preview.step(13s));
    CHECK(preview.state().tick == paused_tick + 10);
    const auto stepped = preview.state().tick;
    accepted(preview.poll(14s, false));
    CHECK(preview.state().tick == stepped);
    CHECK(preview.state().alpha == 1);
    CHECK(status().at("last_operation").at("op") == "single_step");
    accepted(preview.pause(false, 14500ms));
    CHECK(preview.state().running);
    CHECK(preview.state().tick == stepped);
    CHECK(preview.state().alpha == 1);
    accepted(preview.poll(14520ms, false));
    CHECK(preview.state().tick == stepped + 1);
    const auto closed = take(session.close(CloseChoice::reject, session.state().revision));
    CHECK(closed.closed);
    // Scoped cleanup remains safe after the owning project was closed.
    accepted(preview.stop());
    REQUIRE(session.open("Project.sharkproject"));
    CHECK_FALSE(session.state().dirty);
    accepted(preview.start(entity(1), session.state().revision, "physics-test", 15s));
    CHECK(preview.state().tick == 0);
    accepted(preview.stop());
}

TEST_CASE("Script drafts use exact file revisions and preserve external conflicts",
          "[editor-physics]") {
    Fixture fixture;
    auto& session = *fixture.session;
    const auto before = session.state();
    ScriptPanel script{session};
    accepted(script.create("scripts/main.lua"));
    CHECK(script.has_changes());
    accepted(script.edit("return 1\n"));
    accepted(script.write());
    CHECK_FALSE(script.has_changes());
    CHECK(read(fixture.root / "scripts/main.lua") == "return 1\n");
    CHECK(session.state() == before);
    accepted(script.edit("return 2\n"));
    {
        std::ofstream out{fixture.root / "scripts/main.lua", std::ios::binary | std::ios::trunc};
        out << "-- external\n";
    }
    auto rejected = script.write();
    REQUIRE_FALSE(rejected);
    CHECK(rejected.error().code == ErrorCode::conflict);
    CHECK(script.has_changes());
    CHECK_FALSE(script.uncertain());
    CHECK(script.text() == "return 2\n");
    CHECK(read(fixture.root / "scripts/main.lua") == "-- external\n");
    CHECK_FALSE(script.open("scripts/main.lua"));
    accepted(script.discard());
    accepted(script.open("scripts/main.lua"));
    CHECK(script.text() == "-- external\n");
    accepted(script.discard());
}

TEST_CASE("Preview exposes script output and recovers from failed source", "[editor-physics]") {
    Fixture fixture{"function on_init( invalid"};
    auto& session = *fixture.session;
    const auto before = session.state();
    PhysicsPanel preview{session};
    const auto path = fixture.root / "scripts/main.lua";
    std::filesystem::rename(path, fixture.root / "hidden.lua");
    const auto missing = preview.start(entity(1), before.revision, "physics-test", 0ns);
    REQUIRE_FALSE(missing);
    CHECK_FALSE(preview.state().uncertain);
    CHECK_FALSE(preview.state().active);
    std::filesystem::rename(fixture.root / "hidden.lua", path);
    const auto failed = preview.start(entity(1), before.revision, "physics-test", 0ns);
    REQUIRE_FALSE(failed);
    CHECK(failed.error().context.path == "scripts/main.lua");
    CHECK_FALSE(preview.state().uncertain);
    CHECK_FALSE(preview.state().active);
    ScriptPanel script{session};
    accepted(script.open("scripts/main.lua"));
    accepted(script.edit(R"lua(
        function on_init() shark.log.info('hello') end
        function on_fixed_update() shark.log.info('tick') end
        function on_destroy() shark.log.info('goodbye') end
    )lua"));
    accepted(script.write());
    accepted(preview.start(entity(1), before.revision, "physics-test", 1ns));
    REQUIRE(preview.state().active);
    REQUIRE(preview.script_details().size() == 1);
    CHECK(preview.script_details()[0].find("hello") != std::string::npos);
    accepted(preview.pause(true, 1ns));
    accepted(preview.step(2ns));
    REQUIRE(preview.script_details().size() == 2);
    CHECK(preview.script_details()[1].find("tick") != std::string::npos);
    accepted(preview.stop());
    REQUIRE(preview.script_details().size() == 3);
    CHECK(preview.script_details()[2].find("goodbye") != std::string::npos);
    CHECK(session.state() == before);
    accepted(script.discard());
}

TEST_CASE("Faulted script preview stays quiescent after its contextual failure",
          "[editor-physics]") {
    Fixture fixture{R"lua(
        function on_fixed_update() while true do end end
    )lua"};
    auto& session = *fixture.session;
    PhysicsPanel preview{session};
    accepted(preview.start(entity(1), session.state().revision, "physics-test", 0ns));
    const auto failure = preview.poll(20ms, false);
    REQUIRE_FALSE(failure);
    CHECK(failure.error().context.path == "scripts/main.lua");
    CHECK(failure.error().context.entity_id == entity(2).value().to_string());
    CHECK(preview.state().faulted);
    CHECK_FALSE(preview.state().running);
    REQUIRE(preview.state().last);
    CHECK_FALSE(preview.state().last->success);
    CHECK(preview.state().mode() == "faulted");
    const auto tick = preview.state().tick;
    // Repeated display frames must not produce a generic replacement error,
    // advance the faulted owner, or invoke the callback again.
    accepted(preview.poll(40ms, false));
    accepted(preview.poll(60ms, true));
    CHECK(preview.state().faulted);
    CHECK(preview.state().tick == tick);
    accepted(preview.stop());
}
