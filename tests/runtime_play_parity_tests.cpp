#include "export_content_stage.hpp"
#include "gpu_shader_fixture.hpp"
#include "physics_panel.hpp"

#include <shark/client/action_bindings.hpp>
#include <shark/client/runtime_play.hpp>
#include <shark/play_audio.hpp>
#include <shark/prepared_startup.hpp>
#include <shark/tools/audio_asset.hpp>

#include <catch2/catch_test_macros.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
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

constexpr std::string_view audio_game = R"lua(
    function on_init()
        shark.audio.set_volume(0.5)
        shark.audio.set_looping(true)
        shark.audio.play()
    end
    function on_fixed_update()
        local tick = shark.time.tick()
        if tick == 1 then shark.audio.pause()
        elseif tick == 2 then shark.audio.resume()
        elseif tick == 3 then shark.audio.set_volume(0.25)
        elseif tick == 4 then shark.audio.stop()
        elseif tick == 5 then
            shark.audio.set_looping(false)
            shark.audio.play()
        end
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

void write_words(const fs::path& path, std::span<const std::uint32_t> words) {
    std::ofstream file(path, std::ios::binary);
    for (auto word : words)
        for (unsigned shift = 0; shift < 32; shift += 8)
            file.put(static_cast<char>((word >> shift) & 255U));
    file.close();
    REQUIRE(file);
}

void stage_project(const fs::path& root, ProjectFiles& files, const ProjectPath& path,
                   const ProjectDocument& project, AuthoredEntityId eye,
                   std::optional<ProjectPath> audio) {
    const auto source = root / "project";
    auto loaded = take(files.load_scene(project, project.startup_scene));
    auto catalog = take(AssetCatalog::create(files, project.project));
    AudioAssetImporter importer;
    const std::array<AssetImporter*, 1> registry{&importer};
    auto imports = take(AssetImports::open(files, *catalog, project.project, registry));
    const AssetTargetProfile target{"development", AssetAudience::client};
    if (audio) {
        const auto clip = take(files.read_asset_metadata(*audio)).source.document.asset;
        const auto revision = take(catalog->refresh(std::array{*audio}, take(catalog->revision())));
        const auto cache = take(imports->revision());
        auto captured = take(imports->prepare(clip, target, revision, cache));
        take(imports->publish(std::move(captured), revision, cache));
    }
    auto candidate =
        take(prepare_client_export(*loaded.owner, *catalog, *imports,
                                   {eye, take(loaded.owner->status()).revision,
                                    take(catalog->revision()), take(imports->revision()), target}));
    write_words(root / "vs.spv", test::shaders::scene_vs_words);
    write_words(root / "ps.spv", test::shaders::scene_ps_words);
    const auto stage =
        take(stage_client_export(candidate, {files, path, project, *catalog}, source,
                                 root / "vs.spv", root / "ps.spv", root / "package"));
    take(validate_client_export(candidate, *loaded.owner, *catalog, *imports));
    take(validate_export_content_stage(stage, files));
}

void stage_game(const fs::path& root, AuthoredEntityId eye, AuthoredEntityId actor,
                bool with_audio = false) {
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
    if (with_audio) {
        camera.audio_listener = AudioListener{};
        player.audio_source =
            AudioSource{.clip = AssetId{take(generate_stable_id())}, .min_distance = 10.0};
    }
    SourceEntity trigger{AuthoredEntityId{take(generate_stable_id())}, {}, {"Trigger"}};
    trigger.rigid_body = RigidBody{};
    trigger.rigid_body->is_trigger = true;
    trigger.rigid_body->half_extents = {4, 4, 4};
    take(files->write_scene(project, {project.project, scene, {}, {camera, player, trigger}}, {}));
    take(files->write_project(path, project, {}));
    const auto script = take(ProjectPath::parse(player.script->source));
    take(files->write_text(script, with_audio ? audio_game : game, {}));
    take(files->write_asset_metadata(take(asset_sidecar_path(script)),
                                     {project.project, AssetId{take(generate_stable_id())},
                                      "script", "Shark parity fixture", "MIT", "shark.lua",
                                      AssetAudience::client, R"({"api_version":1})"},
                                     {}));

    std::optional<ProjectPath> audio;
    if (with_audio) {
        // Original RIFF/WAVE, mono PCM16, two source frames at +0.5 and -0.5.
        constexpr std::array<std::uint32_t, 12> wave{
            0x46464952, 40,    0x45564157, 0x20746d66, 16, 0x00010001,
            48000,      96000, 0x00100002, 0x61746164, 4,  0xc0004000};
        write_words(source / "effect.wav", wave);
        const auto clip = player.audio_source->clip;
        const auto sidecar = take(ProjectPath::parse("effect.wav.sharkasset"));
        take(files->write_asset_metadata(sidecar,
                                         {project.project, clip, "audio", "Shark parity fixture",
                                          "MIT", "shark.audio", AssetAudience::client, "{}"},
                                         {}));
        audio = sidecar;
    }
    stage_project(root, *files, path, project, eye, audio);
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

struct CapturedAudio final : PlayAudioOutput {
    std::array<float, 800 * 2> last{};
    std::size_t blocks{}, resets{}, invalid{};

    void submit(std::span<const float> stereo) noexcept override {
        if (stereo.size() == last.size())
            std::copy(stereo.begin(), stereo.end(), last.begin());
        else
            ++invalid;
        ++blocks;
    }
    void reset() noexcept override {
        ++resets;
    }
};

TEST_CASE("FeatureWorld beacon survives export and repeated scene unload", "[editor-physics]") {
    Scratch scratch;
    const auto source = scratch.root / "project";
    constexpr std::string_view sidecar = "assets/beacon.wav.sharkasset";
    const AuthoredEntityId eye{take(StableId::parse("24ab0000-0000-4000-8000-000000000004"))};
    for (const auto* path :
         {"Audio.sharkproject", "scenes/Audio.sharkscene", "scripts/beacon.lua",
          "scripts/beacon.lua.sharkasset", "assets/beacon.wav", sidecar.data()}) {
        fs::create_directories((source / path).parent_path());
        fs::copy_file(fs::path{"assets/FeatureWorld/Audio"} / path, source / path);
    }
    {
        auto files = take(ProjectFiles::open(source));
        const auto path = take(ProjectPath::parse("Audio.sharkproject"));
        const auto project = take(files->read_project(path)).source.document;
        stage_project(scratch.root, *files, path, project, eye, take(ProjectPath::parse(sidecar)));
    }
    CapturedAudio editor_output, runtime_output;
    auto project = take(ProjectSession::create(source, "Audio.sharkproject", &editor_output));
    take(project->refresh_asset_inventory(std::array{sidecar}));
    PhysicsPanel play{*project};
    const auto revision = project->state().revision;
    const auto package = scratch.root / "package/bin" / prepared_startup_filename;
    // The one-second PCM16 clip peaks at 12904 in its first 800 frames.
    // The beacon at five meters has half gain, the local reply has no attenuation.
    constexpr float peak = 12904.F / 32768.F;
    const PlayAudioStats queued{0, 2, 1, 0, 0, 0.F, true};
    for (std::size_t run = 0; run < 2; ++run) {
        CAPTURE(run);
        take(play.start(eye, revision, "development", 0ns));
        take(play.pause(true, 0ns));
        auto runtime = take(RuntimePlay::open(package, &runtime_output));
        REQUIRE(runtime->startup().scripts);
        REQUIRE(runtime->startup().audio);
        REQUIRE(runtime->startup().audio->size() == 1);
        REQUIRE(play.state().audio == queued);
        REQUIRE(runtime->audio() == queued);
        auto input = take(InputActions::create(default_play_actions));
        for (std::size_t tick = 0; tick <= 60; ++tick) {
            CAPTURE(tick);
            std::string_view action;
            switch (tick) {
            case 29:
            case 34:
                action = "primary";
                break;
            case 30:
            case 31:
                action = "jump";
                break;
            case 33:
                action = "interact";
                break;
            }
            const std::array tap{ActionEvent{action, ActionEdge::press},
                                 ActionEvent{action, ActionEdge::release}};
            const auto events = std::span<const ActionEvent>{tap}.first(action.empty() ? 0 : 2);
            take(play.step(0ns, events));
            take(runtime->step(take(input.inject(tick, events))));
            const auto audio = runtime->audio();
            REQUIRE(play.state().audio == audio);
            REQUIRE(editor_output.last == runtime_output.last);
            CHECK(audio.frames == (tick + 1) * 800);
            CHECK(audio.playing == (tick < 29 || tick == 30 || tick == 33 ? 1U : 2U));
            CHECK(audio.paused == (tick == 30 ? 1U : 0U));
            if (tick == 0 || tick == 60)
                CHECK(audio.peak == peak * .25F);
            if (tick == 29 || tick == 34)
                CHECK(audio.peak == peak * .5F);
            if (tick == 30 || tick == 33)
                CHECK(audio.peak == 0.F);
            if (tick == 31)
                CHECK(audio.peak == 10526.F / 65536.F);
        }
        take(play.stop());
        CHECK(play.state().audio == PlayAudioStats{});
        if (run == 0) {
            take(runtime->stop());
            CHECK(runtime->audio() == PlayAudioStats{});
        }
        runtime.reset(); // Unload the second session with both voices still playing.
        CHECK(editor_output.resets == run + 1);
        CHECK(runtime_output.resets == run + 1);
        CHECK(project->state().revision == revision);
    }
    CHECK(editor_output.invalid + runtime_output.invalid == 0);
    CHECK(editor_output.blocks == 122);
    CHECK(runtime_output.blocks == 122);
}

TEST_CASE("Lua sound controls mix the same frozen clip in Editor, Runtime and terminal",
          "[editor-physics]") {
    Scratch scratch;
    const AuthoredEntityId eye{take(generate_stable_id())}, actor{take(generate_stable_id())};
    stage_game(scratch.root, eye, actor, true);
    CapturedAudio editor_output, runtime_output;
    auto project =
        take(ProjectSession::create(scratch.root / "project", "game.sharkproject", &editor_output));
    const auto revision = project->state().revision;
    PhysicsPanel play{*project};
    const auto package = scratch.root / "package/bin" / prepared_startup_filename;
    take(
        project->refresh_asset_inventory(std::array<std::string_view, 1>{"effect.wav.sharkasset"}));
    take(play.start(eye, revision, "development", 0ns));
    take(play.pause(true, 0ns));
    auto runtime = take(RuntimePlay::open(package, &runtime_output));
    const PlayAudioStats queued{0, 1, 1, 0, 0, 0.F, true};
    CHECK(play.state().audio == queued);
    CHECK(runtime->audio() == queued);
    CHECK(editor_output.blocks == 0);
    CHECK(runtime_output.blocks == 0);

    constexpr std::array<PlayAudioStats, 7> expected{{
        {800, 1, 0, 1, 0, .25F, true},
        {1600, 1, 0, 0, 1, 0.F, true},
        {2400, 1, 0, 1, 0, .25F, true},
        {3200, 1, 0, 1, 0, .125F, true},
        {4000, 1, 0, 0, 0, 0.F, true},
        {4800, 1, 0, 0, 0, .125F, true},
        {5600, 1, 0, 0, 0, 0.F, true},
    }};
    auto input = take(InputActions::create(default_play_actions));
    for (std::size_t i = 0; i < expected.size(); ++i) {
        CAPTURE(i);
        take(play.step(0ns));
        take(runtime->step(take(input.inject(i))));
        CHECK(play.state().audio == expected[i]);
        CHECK(runtime->audio() == expected[i]);
        CHECK(editor_output.blocks == i + 1);
        CHECK(runtime_output.blocks == i + 1);
        CHECK(std::ranges::equal(editor_output.last, runtime_output.last));
        const float peak = expected[i].peak;
        const std::array prefix{peak, peak, -peak, -peak};
        CHECK(std::ranges::equal(std::span{editor_output.last}.first<4>(), prefix));
    }
    take(play.stop());
    take(runtime->stop());
    CHECK(editor_output.resets == 1);
    CHECK(runtime_output.resets == 1);
    CHECK(play.state().audio == PlayAudioStats{});
    CHECK(runtime->audio() == PlayAudioStats{});

    const auto call = [&](const Json& params) {
        auto reply = take(project->request("scene.physics", params.dump()));
        INFO(reply.json);
        REQUIRE_FALSE(reply.failed);
        return Json::parse(reply.json).at("result");
    };
    const auto idle = call({{"op", "status"}});
    const auto start = call({{"op", "start"},
                             {"owner_scope", idle.at("owner_scope")},
                             {"expected_generation", idle.at("generation")},
                             {"expected_revision", idle.at("last_start").at("source_revision")},
                             {"camera", eye.value().to_string()},
                             {"target", {{"id", "development"}, {"side", "client"}}}});
    CHECK(start.at("audio").at("queued") == 1);
    // The running session retains its immutable sound. A new owner must check
    // the source again even though the catalog and cache revisions are unchanged.
    write_words(scratch.root / "project/effect.wav", std::array<std::uint32_t, 1>{0});
    const Json step{{"op", "step"},
                    {"session_id", start.at("session_id")},
                    {"ticks", 1},
                    {"sequence", "1"},
                    {"expected_tick", "0"}};
    const auto first = call(step);
    CHECK(first.at("audio").at("frames") == "800");
    CHECK(first.at("audio").at("peak") == .25F);
    CHECK(call(step) == first);
    CHECK(call({{"op", "status"}}).at("audio") == first.at("audio"));
    CHECK(editor_output.blocks == expected.size() + 1);
    call({{"op", "stop"}, {"session_id", start.at("session_id")}});
    CHECK(editor_output.resets == 2);
    CHECK(project->state().revision == revision);
    CHECK_FALSE(play.start(eye, revision, "development", 0ns));
    CHECK_FALSE(play.state().active);
    CHECK(editor_output.blocks == expected.size() + 1);
    CHECK(editor_output.invalid == 0);
    CHECK(runtime_output.invalid == 0);
    auto reopened = take(RuntimePlay::open(package));
    CHECK(reopened->audio() == queued);
    take(reopened->stop());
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
