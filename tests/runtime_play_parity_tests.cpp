#include "export_content_stage.hpp"
#include "gpu_shader_fixture.hpp"
#include "physics_panel.hpp"

#include <shark/client/action_bindings.hpp>
#include <shark/client/runtime_play.hpp>
#include <shark/prepared_startup.hpp>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>

namespace {
using namespace shark;
using namespace shark::client;
using namespace shark::editor;
using namespace shark::tools;
using namespace std::chrono_literals;
namespace fs = std::filesystem;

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

TEST_CASE("Recorded input drives the same Lua score, contacts and body poses in Editor and Runtime",
          "[editor-physics]") {
    Scratch scratch;
    const AuthoredEntityId eye{take(generate_stable_id())}, actor{take(generate_stable_id())};
    stage_game(scratch.root, eye, actor);
    auto project = take(ProjectSession::create(scratch.root / "project", "game.sharkproject"));
    const auto original = project->state();
    PhysicsPanel play{*project};
    take(play.start(eye, original.revision, "development", 0ns));
    take(play.pause(true, 0ns));
    auto runtime =
        take(RuntimePlay::open(scratch.root / "package/bin" / prepared_startup_filename));
    const auto& scene = runtime->content().scene();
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
    const std::array recording{press, held, repeat, device.capture(), device.capture()};
    constexpr std::array scores{11, 12, 15, 118, 118};
    auto editor_map = take(ActionBindings::for_play());
    auto runtime_map = take(ActionBindings::for_play());
    double previous_y = 0;
    for (std::size_t tick = 0; tick < recording.size(); ++tick) {
        CAPTURE(tick);
        const auto events = take(editor_map.sample(recording[tick]));
        take(play.step(0ns, events));
        take(runtime->step(take(runtime_map.resolve(tick, recording[tick]))));
        REQUIRE(play.state().tick == tick + 1);
        const bool ended = scores[tick] >= 100;
        CHECK(runtime->hud() == PlayHud{scores[tick], false, ended, ended});
        CHECK(play.state().hud == runtime->hud(true));
        compare(ScriptPhase::fixed_update, "score=" + std::to_string(scores[tick]));
        const auto bodies = take(play.debug_bodies());
        REQUIRE(bodies.size() == 2);
        const auto& player = bodies[bodies.front().settings.is_trigger ? 1 : 0];
        const auto pose = take(scene.entity_state(body)).local_transform;
        CHECK(pose.translation.y < previous_y);
        CHECK(pose.translation == player.pose.translation);
        previous_y = pose.translation.y;
    }
    take(play.stop());
    take(runtime->stop());
    compare(ScriptPhase::destroy, "final=118");
    CHECK(runtime->hud() == PlayHud{});
    CHECK(play.state().hud == PlayHud{});
    CHECK(play.script_details().size() == recording.size() + 2);
    CHECK(project->state() == original);
}
} // namespace
