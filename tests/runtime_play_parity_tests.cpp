#include "export_content_stage.hpp"
#include "gpu_shader_fixture.hpp"
#include "physics_panel.hpp"

#include <shark/client/action_bindings.hpp>
#include <shark/client/runtime_play.hpp>
#include <shark/prepared_startup.hpp>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <vector>

namespace {
using namespace shark;
using namespace shark::client;
using namespace shark::editor;
using namespace shark::tools;
using namespace std::chrono_literals;
namespace fs = std::filesystem;
using Json = nlohmann::json;

template <typename T> T take(Result<T> result) {
    if (!result)
        FAIL(result.error().context.operation << " " << result.error().message);
    return std::move(result).value();
}

// Score belongs to the Lua instance. The first contact enables subsequent
// primary taps, and each fixed callback must follow exactly one update.
constexpr std::string_view game = R"lua(
    local score, updates, ready = 0, 0, false
    function on_init() shark.hud.show(0, false, false, false) shark.log.info("start") end
    function on_update() updates = updates + 1 end
    function on_fixed_update()
        assert(updates == shark.time.tick() + 1 and shark.time.delta() == 1 / 60)
        local jump = shark.input.action("jump")
        local tap = shark.input.action("primary")
        if jump.pressed then score = score + 10 end
        if jump.held then score = score + 1 end
        if jump.repeated then score = score + 2 end
        if jump.released then score = score + 3 end
        if ready and tap.pressed and tap.released then score = score + 100 end
        if shark.input.action("restart").pressed then score = 0 end
        shark.hud.show(score, false, score >= 100, score >= 100)
        shark.log.info("score=" .. score)
    end
    function on_contact_enter(other, self_trigger, other_trigger, tick)
        assert(not ready and not self_trigger and other_trigger and tick == 1)
        ready = true
    end
    function on_destroy()
        local _, vy = shark.physics.velocity()
        assert(vy < 0)
        shark.log.info("final=" .. score)
    end
)lua";

struct Scratch {
    fs::path root =
        fs::temp_directory_path() / ("shark-play-parity-" + take(generate_stable_id()).to_string());
    ~Scratch() {
        std::error_code ignored;
        fs::remove_all(root, ignored);
    }
};

void write_shader(const fs::path& path, std::span<const std::uint32_t> words) {
    std::ofstream file(path, std::ios::binary);
    for (auto word : words)
        for (unsigned shift = 0; shift < 32; shift += 8)
            file.put(static_cast<char>((word >> shift) & 255U));
    file.close();
    REQUIRE(file);
}

void stage_game(const fs::path& root, AuthoredEntityId eye, AuthoredEntityId actor) {
    const auto source = root / "project";
    REQUIRE(fs::create_directories(source / "scripts"));
    auto files = take(ProjectFiles::open(source));
    const auto path = take(ProjectPath::parse("game.sharkproject"));
    const SceneId scene{take(generate_stable_id())};
    ProjectDocument project{ProjectId{take(generate_stable_id())},
                            WorldId{take(generate_stable_id())},
                            {"Parity"},
                            scene,
                            {{scene, take(ProjectPath::parse("game.sharkscene"))}}};
    SourceEntity camera{eye, {}, {"Camera"}};
    camera.camera = Camera{};
    camera.transform.translation = {0, 0, 5};
    SourceEntity player{actor, {}, {"Player"}};
    player.mesh_renderer = MeshRenderer{builtin_cube_asset_id()};
    player.rigid_body = RigidBody{BodyMotion::dynamic_body};
    player.script = Script{"scripts/score.lua", true};
    SourceEntity trigger{AuthoredEntityId{take(generate_stable_id())}, {}, {"Trigger"}};
    trigger.rigid_body = RigidBody{};
    trigger.rigid_body->is_trigger = true;
    trigger.rigid_body->half_extents = {4, 4, 4};
    take(files->write_scene(project, {project.project, scene, {}, {camera, player, trigger}}, {}));
    take(files->write_project(path, project, {}));
    const auto script = take(ProjectPath::parse(player.script->source));
    take(files->write_text(script, game, {}));
    take(files->write_asset_metadata(take(asset_sidecar_path(script)),
                                     {project.project, AssetId{take(generate_stable_id())},
                                      "script", "Shark parity fixture", "MIT", "shark.lua",
                                      AssetAudience::client, R"({"api_version":1})"},
                                     {}));

    auto loaded = take(files->load_scene(project, scene));
    auto catalog = take(AssetCatalog::create(*files, project.project));
    auto imports = take(AssetImports::open(*files, *catalog, project.project, {}));
    auto candidate = take(prepare_client_export(*loaded.owner, *catalog, *imports,
                                                {eye,
                                                 take(loaded.owner->status()).revision,
                                                 take(catalog->revision()),
                                                 take(imports->revision()),
                                                 {"development", AssetAudience::client}}));
    write_shader(root / "vs.spv", test::shaders::scene_vs_words);
    write_shader(root / "ps.spv", test::shaders::scene_ps_words);
    const auto stage =
        take(stage_client_export(candidate, {*files, path, project, *catalog}, source,
                                 root / "vs.spv", root / "ps.spv", root / "package"));
    take(validate_export_content_stage(stage, *files));
}

struct Frame {
    InputSnapshot raw;
    int score;
    std::vector<Json> input{};
};

auto record_game() {
    InputState device;
    REQUIRE(device.on_focus(true) == InputEventResult::accepted);
    REQUIRE(device.on_key(Key::space, ButtonAction::press) == InputEventResult::accepted);
    const auto press = device.capture();
    const auto held = device.capture();
    REQUIRE(device.on_key(Key::space, ButtonAction::repeat) == InputEventResult::accepted);
    const auto repeat = device.capture();
    REQUIRE(device.on_key(Key::space, ButtonAction::release) == InputEventResult::accepted);
    REQUIRE(device.on_mouse_button(MouseButton::left, ButtonAction::press) ==
            InputEventResult::accepted);
    REQUIRE(device.on_mouse_button(MouseButton::left, ButtonAction::release) ==
            InputEventResult::accepted);

    const auto tap = device.capture();
    const auto idle = device.capture();
    REQUIRE(device.on_key(Key::r, ButtonAction::press) == InputEventResult::accepted);
    REQUIRE(device.on_key(Key::r, ButtonAction::release) == InputEventResult::accepted);
    const auto restart = device.capture();
    REQUIRE(device.on_key(Key::space, ButtonAction::press) == InputEventResult::accepted);
    const auto again = device.capture();
    REQUIRE(device.on_focus(false) == InputEventResult::accepted);
    const auto lost = device.capture();
    REQUIRE(device.on_focus(true) == InputEventResult::accepted);

    // Supply the terminal's named changes independently of both physical maps.
    const auto edge = [](std::string_view action, std::string_view change) {
        return Json{{"action", action}, {"edge", change}};
    };
    return std::array{
        Frame{press, 11, {edge("jump", "press")}},
        Frame{held, 12},
        Frame{repeat, 15, {edge("jump", "repeat")}},
        Frame{tap,
              118,
              {edge("jump", "release"), edge("primary", "press"), edge("primary", "release")}},
        Frame{idle, 118},
        Frame{restart, 0, {edge("restart", "press"), edge("restart", "release")}},
        Frame{again, 11, {edge("jump", "press")}},
        Frame{lost, 14, {edge("jump", "release")}},
        Frame{device.capture(), 14}};
}

TEST_CASE("Recorded gameplay survives replay across Editor, packaged Runtime and terminal",
          "[editor-physics]") {
    Scratch scratch;
    const AuthoredEntityId eye{take(generate_stable_id())}, actor{take(generate_stable_id())};
    stage_game(scratch.root, eye, actor);
    auto project = take(ProjectSession::create(scratch.root / "project", "game.sharkproject"));
    const auto original = project->state();
    PhysicsPanel play{*project};

    const auto recording = record_game();
    std::vector<double> heights(recording.size());
    std::optional<StableId> previous_session;
    std::uint64_t previous_instance{};
    for (int run = 0; run < 2; ++run) {
        CAPTURE(run);
        take(play.start(eye, original.revision, "development", 0ns));
        take(play.pause(true, 0ns));
        auto runtime =
            take(RuntimePlay::open(scratch.root / "package/bin" / prepared_startup_filename));
        const auto& scene = runtime->content().scene();
        REQUIRE(play.state().session_id);
        CHECK(play.state().session_id != previous_session);
        previous_session = play.state().session_id;
        const auto instance = take(scene.stats()).instance;
        CHECK(instance != previous_instance);
        previous_instance = instance;
        const auto body = take(scene.find(actor));
        const auto compare = [&](ScriptPhase phase, const std::string& expected) {
            const auto logs = take(runtime->take_logs());
            REQUIRE(logs.size() == 1);
            CHECK(logs.front().phase == phase);
            CHECK(logs.front().message == expected);
            REQUIRE_FALSE(play.script_details().empty());
            CHECK(play.script_details().back().ends_with(": " + expected));
        };
        compare(ScriptPhase::init, "start");
        CHECK(runtime->hud() == PlayHud{0});
        CHECK(play.state().hud == runtime->hud(true));

        auto editor_map = take(ActionBindings::for_play());
        auto runtime_map = take(ActionBindings::for_play());
        double previous_y = 0;
        for (std::size_t tick = 0; tick < recording.size(); ++tick) {
            CAPTURE(tick);
            const auto events = take(editor_map.sample(recording[tick].raw));
            take(play.step(0ns, events));
            take(runtime->step(take(runtime_map.resolve(tick, recording[tick].raw))));
            REQUIRE(play.state().tick == tick + 1);
            const bool ended = recording[tick].score >= 100;
            CHECK(runtime->hud() == PlayHud{recording[tick].score, false, ended, ended});
            CHECK(play.state().hud == runtime->hud(true));
            compare(ScriptPhase::fixed_update, "score=" + std::to_string(recording[tick].score));
            const auto bodies = take(play.debug_bodies());
            REQUIRE(bodies.size() == 2);
            const auto& player = bodies[bodies.front().settings.is_trigger ? 1 : 0];
            const auto pose = take(scene.entity_state(body)).local_transform;
            CHECK(pose.translation.y < previous_y);
            CHECK(pose.translation == player.pose.translation);
            if (run == 0)
                heights[tick] = pose.translation.y;
            else
                CHECK(pose.translation.y == heights[tick]);
            previous_y = pose.translation.y;
        }
        take(play.stop());
        take(runtime->stop());
        compare(ScriptPhase::destroy, "final=14");
        CHECK(runtime->hud() == PlayHud{});
        CHECK(play.state().hud == PlayHud{});
        CHECK(play.script_details().size() == recording.size() + 2);
        REQUIRE(project->state_current());
        CHECK(project->state() == original);
    }

    const auto call = [&](const Json& params) -> Json {
        auto reply = take(project->request("scene.physics", params.dump()));
        INFO(reply.json);
        REQUIRE_FALSE(reply.failed);
        return Json::parse(reply.json).at("result");
    };
    const auto idle = call({{"op", "status"}});
    const Json start{{"op", "start"},
                     {"owner_scope", idle.at("owner_scope")},
                     {"expected_generation", idle.at("generation")},
                     {"expected_revision", idle.at("last_start").at("source_revision")},
                     {"camera", eye.value().to_string()},
                     {"target", {{"id", "development"}, {"side", "client"}}}};
    const auto opened = call(start);
    const auto& session = opened.at("session_id");
    CHECK(session != previous_session->to_string());
    CHECK(opened.at("hud").at("score") == 0);
    for (std::size_t tick = 0; tick < recording.size(); ++tick) {
        CAPTURE(tick);
        const auto& frame = recording[tick];
        const Json step{{"op", "step"},
                        {"ticks", 1},
                        {"session_id", session},
                        {"sequence", std::to_string(tick + 1)},
                        {"expected_tick", std::to_string(tick)},
                        {"input", frame.input}};
        const auto result = call(step);
        REQUIRE(result.at("success") == true);
        CHECK(result.at("tick") == std::to_string(tick + 1));
        CHECK(result.at("events").size() == (tick == 0 ? 1U : 0U));
        CHECK(result.at("script_logs").at(0).at("message") ==
              "score=" + std::to_string(frame.score));
        const bool ended = frame.score >= 100;
        CHECK(result.at("hud") == Json{{"score", frame.score},
                                       {"paused", true},
                                       {"game_over", ended},
                                       {"restart", ended}});
        if (tick == 3) {
            CHECK(call(step) == result);
            CHECK(call(start) == opened);
        }
        const auto query = call({{"op", "query"},
                                 {"session_id", session},
                                 {"expected_tick", result.at("tick")},
                                 {"expected_sequence", result.at("next_sequence")},
                                 {"bodies_only", true}});
        const auto& bodies = query.at("entities");
        REQUIRE(bodies.size() == 2);
        const auto& player =
            bodies[bodies.front().at("entity_id") == actor.value().to_string() ? 0 : 1];
        CHECK(player.at("physics_body").at("pose").at("translation") ==
              Json::array({0, heights[tick], 0}));
    }
    const Json stop{{"op", "stop"}, {"session_id", session}};
    const auto stopped = call(stop);
    CHECK(stopped.at("script_error_count") == 0);
    CHECK(stopped.at("script_logs").at(0).at("message") == "final=14");
    CHECK(call(stop) == stopped);
    CHECK(call({{"op", "status"}}).at("hud").is_null());
    REQUIRE(project->state_current());
    CHECK(project->state() == original);
}
} // namespace
