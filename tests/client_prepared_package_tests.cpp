#include "window_loop.hpp"
#include <shark/client/action_bindings.hpp>
#include <shark/client/prepared_package.hpp>
#include <shark/client/runtime_play.hpp>
#include <shark/client/scene_launch.hpp>
#include <sstream>

#include "gpu_shader_fixture.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <fstream>

namespace {
using namespace shark;
using namespace shark::client;
template <typename T> T take(Result<T> result) {
    if (!result) {
        INFO(result.error().message);
        INFO(result.error().context.path);
    }
    REQUIRE(result);
    return std::move(result).value();
}
template <typename Id> Id id(char digit) {
    std::string value = "10000000-0000-4000-8000-000000000000";
    value.back() = digit;
    return Id{take(StableId::parse(value))};
}
std::vector<std::byte> shader_bytes(std::span<const std::uint32_t> words) {
    std::vector<std::byte> result;
    for (const auto word : words)
        for (unsigned shift = 0; shift < 32; shift += 8)
            result.push_back(static_cast<std::byte>((word >> shift) & 255U));
    return result;
}
PreparedFileIdentity identity(std::span<const std::byte> bytes) {
    return {static_cast<std::uint32_t>(bytes.size()), take(sha256(bytes))};
}
void write(const std::filesystem::path& path, std::span<const std::byte> bytes) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    REQUIRE(stream);
    stream.write(reinterpret_cast<const char*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
    stream.close();
    REQUIRE(stream);
}
struct Package {
    std::filesystem::path root;
    std::filesystem::path path;
    PreparedStartup startup{id<StableId>('1'), id<WorldId>('2'), id<SceneId>('3'),
                            id<AuthoredEntityId>('4'), Name{"Package"}};
    PreparedScene scene{startup.scene, WorldPosition{startup.world, {}, {}}, {}};
    std::vector<std::byte> scene_bytes;
    std::vector<std::byte> vertex = shader_bytes(test::shaders::scene_vs_words);
    std::vector<std::byte> pixel = shader_bytes(test::shaders::scene_ps_words);
    Package() {
        root = std::filesystem::temp_directory_path() /
               ("shark-package-" + take(generate_stable_id()).to_string()) /
               std::filesystem::path{u8"relocated space \u96ea"};
        REQUIRE(std::filesystem::create_directories(root / "content"));
        REQUIRE(std::filesystem::create_directory(root / "assets"));
        path = root / prepared_startup_filename;
        PreparedEntity camera{startup.camera};
        camera.camera = Camera{};
        camera.transform.translation = math::Vec3{0, 0, 5};
        PreparedEntity mesh{id<AuthoredEntityId>('5')};
        mesh.mesh_renderer = MeshRenderer{builtin_cube_asset_id()};
        scene.entities = {camera, mesh};
        publish_scene();
        startup.vertex_shader = identity(vertex);
        startup.pixel_shader = identity(pixel);
        write(root / prepared_startup_vertex_path, vertex);
        write(root / prepared_startup_pixel_path, pixel);
        publish_startup();
    }
    ~Package() {
        std::error_code ignored;
        std::filesystem::remove_all(root.parent_path(), ignored);
    }
    Package(const Package&) = delete;
    Package& operator=(const Package&) = delete;
    void publish_scene() {
        scene_bytes = take(encode_prepared_scene(scene));
        startup.scene_file = identity(scene_bytes);
        write(root / prepared_startup_scene_path, scene_bytes);
    }
    void publish_audio(AssetId asset, std::span<const std::byte> bytes) {
        const auto file = root / prepared_startup_audio_path(asset);
        REQUIRE(std::filesystem::create_directory(file.parent_path()));
        write(file, bytes);
        startup.audio.emplace().push_back({asset, identity(bytes), take(sha256(bytes))});
    }
    void publish_script(std::string text) {
        const PreparedScript script{id<AssetId>('6'), {"scripts/package.lua", std::move(text)}};
        scene.entities[1].script = Script{script.source.path, true};
        publish_scene();
        const auto bytes = take(encode_prepared_scripts(startup, std::array{script}));
        startup.scripts = identity(bytes);
        write(root / prepared_startup_scripts_path, bytes);
        publish_startup();
    }
    void publish_startup() {
        write(path, take(encode_prepared_startup(startup)));
    }
};
} // namespace

TEST_CASE("Package loader owns checked scene shader and identity snapshots without graphics",
          "[prepared-package]") {
    Package package;
    auto first = take(load_prepared_package(package.path));
    CHECK(first.startup == package.startup);
    CHECK(first.content->assets()->size() == 2);
    CHECK(first.vertex_shader.words ==
          std::vector(test::shaders::scene_vs_words.begin(), test::shaders::scene_vs_words.end()));
    CHECK(first.pixel_shader.words ==
          std::vector(test::shaders::scene_ps_words.begin(), test::shaders::scene_ps_words.end()));
    const auto handle = take(first.content->scene().find(package.startup.camera));
    CHECK(take(first.content->scene().entity_state(handle)).camera.has_value());
    const auto digest = first.startup_digest;
    auto second = take(load_prepared_package(package.path));
    CHECK(second.startup_digest == digest);
    CHECK(take(second.content->scene().stats()).instance !=
          take(first.content->scene().stats()).instance);
    package.scene_bytes.back() ^= std::byte{1};
    write(package.root / prepared_startup_scene_path, package.scene_bytes);
    CHECK_FALSE(load_prepared_package(package.path));
    CHECK(take(first.content->scene().entity_state(handle)).camera.has_value());
    CHECK(first.vertex_shader.words.front() == 0x07230203U);
    const auto located = take(default_prepared_startup_path());
    CHECK(located.is_absolute());
    CHECK(located.filename() == prepared_startup_filename);
}

TEST_CASE("Package inspection is inert and loose scenes still require a script closure",
          "[prepared-package]") {
    const PreparedScript script{id<AssetId>('6'), {"scripts/package.lua", "error('never run')"}};
    for (const bool enabled : {true, false}) {
        CAPTURE(enabled);
        Package package;
        const Script expected{script.source.path, enabled};
        package.scene.entities[1].script = expected;
        package.publish_scene();
        if (expected.enabled) {
            package.publish_startup();
            CHECK_FALSE(load_prepared_package(package.path));

            const auto bytes = take(encode_prepared_scripts(package.startup, std::array{script}));
            package.startup.scripts = identity(bytes);
            write(package.root / prepared_startup_scripts_path, bytes);
        }
        package.publish_startup();
        const auto inspected = take(load_prepared_package(package.path));
        const auto entity = take(inspected.content->scene().find(id<AuthoredEntityId>('5')));
        CHECK(take(inspected.content->scene().entity_state(entity)).script == expected);
        if (expected.enabled) {
            REQUIRE(inspected.scripts.size() == 1);
            CHECK(inspected.scripts.front().asset == script.asset);
            CHECK(inspected.scripts.front().source.path == expected.source);
            CHECK(inspected.scripts.front().source.text == script.source.text);
        } else
            CHECK(inspected.scripts.empty());
        if (enabled) {
            const auto failed = RuntimePlay::open(package.path);
            REQUIRE_FALSE(failed);
            CHECK(failed.error().context.path == expected.source);
        } else {
            auto inert = take(RuntimePlay::open(package.path));
            take(inert->stop());
        }
        SceneLaunchOptions options;
        options.content.scene = package.root / prepared_startup_scene_path;
        options.camera = package.startup.camera;
        const auto launched = run_scene("test", options);
        REQUIRE_FALSE(launched);
        CHECK(launched.error().code == ErrorCode::capability_unavailable);
        CHECK(launched.error().context.operation == "client.scene.run");
        CHECK(launched.error().context.path == expected.source);
        CHECK(launched.error().context.entity_id == id<AuthoredEntityId>('5').value().to_string());
    }
}

TEST_CASE("Runtime rejects unbound audio scenes before launch, including later query pages",
          "[prepared-package]") {
    Package package;
    for (int suffix = 100; suffix < 164; ++suffix) {
        const auto uuid = "10000000-0000-4000-8000-000000000" + std::to_string(suffix);
        package.scene.entities.push_back(
            PreparedEntity{AuthoredEntityId{take(StableId::parse(uuid))}});
    }
    auto& entity = package.scene.entities.back();
    SECTION("Source") {
        entity.audio_source = AudioSource{id<AssetId>('6')};
    }
    SECTION("Disabled source") {
        entity.audio_source = AudioSource{.clip = id<AssetId>('6'), .enabled = false};
    }
    SECTION("Listener alone") {
        entity.audio_listener = AudioListener{};
    }
    package.publish_scene();
    package.publish_startup();
    const auto check = [&](const auto& result, std::string_view operation) {
        REQUIRE_FALSE(result);
        CHECK(result.error().code == ErrorCode::capability_unavailable);
        CHECK(result.error().context.operation == operation);
        CHECK(result.error().context.entity_id == entity.id.value().to_string());
        const auto clip =
            entity.audio_source ? id<AssetId>('6').value().to_string() : std::string{};
        CHECK(result.error().context.asset_id == clip);
    };
    check(load_prepared_package(package.path), "client.package.load");
    SceneLaunchOptions options;
    options.content.scene = package.root / prepared_startup_scene_path;
    options.camera = package.startup.camera;
    check(run_scene("test", options), "client.scene.run");
}

TEST_CASE("Lua can restart a playing source within one fixed update", "[prepared-package]") {
    Package package;
    const auto asset = id<AssetId>('7');
    package.scene.entities[1].audio_source =
        AudioSource{.clip = asset, .spatial = false, .play_on_start = true};
    // Only the first sample of this two-tick clip is nonzero.
    std::vector<float> samples(1600, 0.F);
    samples.front() = .5F;
    package.publish_audio(asset, take(prepare_audio_clip({48000, 1, std::move(samples)})));
    package.publish_script(R"(
        function on_fixed_update()
            if shark.time.tick() == 1 then
                shark.audio.stop()
                shark.audio.play()
            end
        end
    )");
    auto active = take(RuntimePlay::open(package.path));
    auto actions = take(InputActions::create(default_play_actions));
    for (std::uint64_t tick = 0; tick < 3; ++tick) {
        take(active->step(take(actions.inject(tick))));
        CHECK(active->audio().peak == (tick < 2 ? .5F : 0.F));
        CHECK(active->audio().playing == (tick < 2 ? 1U : 0U));
    }
}

TEST_CASE("An audio-only package keeps its playback when a replacement clip fails validation",
          "[prepared-package]") {
    Package package;
    auto& source = package.scene.entities[1].audio_source;
    const auto asset = id<AssetId>('7');
    source = AudioSource{asset, 1., true, true, 1., 9., true, true};
    package.scene.entities[0].audio_listener = AudioListener{};
    package.publish_scene();
    auto bytes = take(prepare_audio_clip({48000, 1, {.5F}}));
    const auto file = package.root / prepared_startup_audio_path(asset);
    package.publish_audio(asset, bytes);
    package.publish_startup();
    auto active = take(RuntimePlay::open(package.path));
    CHECK(active->audio().queued == 1);
    auto actions = take(InputActions::create(default_play_actions));
    take(active->step(take(actions.inject(0))));
    CHECK(active->audio() == PlayAudioStats{800, 1, 0, 1, 0, .25F, true});

    SECTION("Valid file under the wrong asset ID") {
        source->clip = id<AssetId>('8');
        package.publish_scene();
    }
    SECTION("Another enabled listener") {
        package.scene.entities[1].audio_listener = AudioListener{};
        package.publish_scene();
    }
    SECTION("Corrupt PCM even after refreshing the outer digest") {
        bytes.back() ^= std::byte{1};
        write(file, bytes);
        CHECK_FALSE(load_prepared_package(package.path));
        package.startup.audio->front().file = identity(bytes);
    }
    package.publish_startup();
    CHECK_FALSE(RuntimePlay::open(package.path));
    take(active->step(take(actions.inject(1))));
    CHECK(active->audio() == PlayAudioStats{1600, 1, 0, 1, 0, .25F, true});
    take(active->stop());
    CHECK(active->audio() == PlayAudioStats{});
}

TEST_CASE("Packaged ticks consume window edges once, pause and restart with fresh bindings",
          "[prepared-package]") {
    using namespace std::chrono_literals;
    Package package;
    package.publish_script(R"(
        local n = 0
        function on_fixed_update()
            local jump = shark.input.action("jump")
            assert(shark.time.tick() == n)
            shark.log.info(jump.pressed and "pressed" or jump.released and "released" or
                           jump.held and "held" or "up")
            n = n + 1
        end
        function on_destroy() shark.log.info("stopped " .. n) end
    )");
    auto play = take(RuntimePlay::open(package.path));
    auto loop = take(OfflineFrameLoop::create(0ns));
    auto bindings = take(ActionBindings::for_play());
    bool paused = false;
    std::ostringstream errors;
    Logger logger{errors};
    InputState device;
    REQUIRE(device.on_focus(true) == InputEventResult::accepted);
    const auto press = [&](Key key) {
        REQUIRE(device.on_key(key, ButtonAction::press) == InputEventResult::accepted);
    };
    const auto poll = [&](MonotonicTime now) {
        GraphicsWindowFrame window;
        window.input = device.capture();
        const auto report = take(shark::client::detail::advance_offline_window(
            window, *loop, now, paused,
            [&](std::uint64_t tick, const InputSnapshot& input) {
                return play->step(take(bindings.resolve(tick, input)));
            },
            logger));
        REQUIRE(report);
        std::vector<std::string> messages;
        for (auto& entry : take(play->take_logs()))
            messages.push_back(entry.message);
        return messages;
    };
    press(Key::space);
    CHECK(poll(1ms).empty());
    CHECK(poll(50ms) == std::vector<std::string>{"pressed", "held", "held"});
    press(Key::f6);
    CHECK(poll(100ms).empty());
    CHECK(paused);
    REQUIRE(device.on_focus(false) == InputEventResult::accepted);
    CHECK(poll(200ms).empty());
    REQUIRE(device.on_focus(true) == InputEventResult::accepted);
    press(Key::f7);
    CHECK(poll(300ms) == std::vector<std::string>{"released"});
    CHECK(play->completed_ticks() == 4);
    press(Key::space);
    auto next = take(RuntimePlay::open(package.path));
    CHECK(take(next->content().scene().stats()).instance !=
          take(play->content().scene().stats()).instance);
    auto rebound = take(ActionBindings::for_play(device.capture()));
    take(next->step(take(rebound.resolve(0, device.capture()))));
    REQUIRE(take(next->take_logs()).at(0).message == "up");
    take(play->stop());
    take(play->stop());
    REQUIRE(take(play->take_logs()).at(0).message == "stopped 4");
    CHECK(take(play->take_logs()).empty());
    CHECK(take(play->content().scene().stats()).closed);
    take(next->stop());
    REQUIRE(take(next->take_logs()).at(0).message == "stopped 1");
}

TEST_CASE("Package replacement and tick failures preserve the original owner and stop once",
          "[prepared-package]") {
    Package package;
    package.publish_script(R"(
        function on_fixed_update()
            if shark.time.tick() == 1 then error("fixed failed") end
        end
        function on_destroy() shark.log.info("destroy") error("destroy failed") end
    )");
    auto play = take(RuntimePlay::open(package.path));
    package.publish_script("function on_init() error('replacement failed') end");
    const auto failed = RuntimePlay::open(package.path);
    REQUIRE_FALSE(failed);
    CHECK(failed.error().context.path == "scripts/package.lua");
    auto actions = take(InputActions::create(default_play_actions));
    const auto first = take(actions.inject(0, std::array{ActionEvent{"jump", ActionEdge::press}}));
    bool rejected = false;
    std::jthread other([&] { rejected = !play->step(first) && !play->stop(); });
    other.join();
    REQUIRE(rejected);
    take(play->step(first));
    CHECK_FALSE(play->step(first));
    auto wrong = take(InputActions::create(default_play_actions, 1));
    CHECK_FALSE(play->step(take(wrong.inject(1))));
    const auto fault = play->step(take(actions.inject(1)));
    REQUIRE_FALSE(fault);
    CHECK(fault.error().context.path == "scripts/package.lua");
    CHECK(play->completed_ticks() == 1);
    CHECK_FALSE(play->step(take(actions.inject(2))));
    const auto stopped = play->stop();
    REQUIRE_FALSE(stopped);
    CHECK(stopped.error().context.path == "scripts/package.lua");
    CHECK(take(play->content().scene().stats()).closed);
    CHECK_FALSE(play->stop());
    REQUIRE(take(play->take_logs()).size() == 1);
    CHECK(take(play->take_logs()).empty());
}

TEST_CASE("Package script snapshots survive missing, corrupt and mismatched replacement bundles",
          "[prepared-package]") {
    Package package;
    const PreparedScript script{id<AssetId>('6'), {"scripts/game.lua", "return 1"}};
    // Two instances share one dependency, even when a renderer is hidden.
    for (auto& entity : package.scene.entities)
        entity.script = Script{script.source.path, true};
    package.scene.entities[1].mesh_renderer->visible = false;
    package.publish_scene();
    const auto file = package.root / prepared_startup_scripts_path;
    auto bytes = take(encode_prepared_scripts(package.startup, std::array{script}));
    package.startup.scripts = identity(bytes);
    package.publish_startup();
    CHECK_FALSE(load_prepared_package(package.path));
    write(file, bytes);
    const auto loaded = take(load_prepared_package(package.path));
    REQUIRE(loaded.scripts.size() == 1);
    std::filesystem::resize_file(file, bytes.size() - 1);
    CHECK_FALSE(load_prepared_package(package.path));
    bytes.back() ^= std::byte{1};
    write(file, bytes);
    const auto corrupt = load_prepared_package(package.path);
    REQUIRE_FALSE(corrupt);
    CHECK(corrupt.error().message.find("SHA-256") != std::string::npos);

    // Correctly hashed files can still be incompatible with the startup scene.
    bytes.back() ^= std::byte{1};
    bytes[8] ^= std::byte{1};
    write(file, bytes);
    package.startup.scripts = identity(bytes);
    package.publish_startup();
    CHECK_FALSE(load_prepared_package(package.path));
    package.startup.scripts.reset();
    const PreparedScript extra{id<AssetId>('7'), {"scripts/unused.lua", "return 2"}};
    const auto unused = take(encode_prepared_scripts(package.startup, std::array{script, extra}));
    write(file, unused);
    package.startup.scripts = identity(unused);
    package.publish_startup();
    CHECK_FALSE(load_prepared_package(package.path));
    CHECK(loaded.scripts.front().source.text == script.source.text);
}

TEST_CASE("Package loader validates external mesh identities and every hidden reference",
          "[prepared-package]") {
    Package package;
    const auto assets = take(PreparedAssets::create());
    auto mesh = *take(assets->find(builtin_cube_asset_id()));
    mesh.asset = id<AssetId>('6');
    const auto bytes = take(encode_prepared_mesh(mesh));
    package.startup.meshes.push_back({mesh.asset, identity(bytes)});
    package.scene.entities[1].mesh_renderer = MeshRenderer{mesh.asset};
    package.scene.entities[1].mesh_renderer->visible = false;
    package.publish_scene();
    write(package.root / prepared_startup_mesh_path(mesh.asset), bytes);
    package.publish_startup();
    auto loaded = take(load_prepared_package(package.path));
    CHECK(loaded.content->assets()->size() == 3);
    package.scene.entities[1].mesh_renderer->mesh_index = 99;
    package.publish_scene();
    package.publish_startup();
    CHECK_FALSE(load_prepared_package(package.path));
    package.scene.entities[1].mesh_renderer->mesh_index = 0;
    package.publish_scene();
    package.startup.meshes[0].asset = id<AssetId>('7');
    write(package.root / prepared_startup_mesh_path(id<AssetId>('7')), bytes);
    package.publish_startup();
    CHECK_FALSE(load_prepared_package(package.path));
}

TEST_CASE("Package loader rejects descriptor identity mismatches missing and corrupt typed inputs",
          "[prepared-package]") {
    Package package;
    auto original = package.startup;
    package.startup.scene = id<SceneId>('8');
    package.publish_startup();
    CHECK_FALSE(load_prepared_package(package.path));
    package.startup = original;
    package.startup.world = id<WorldId>('8');
    package.publish_startup();
    CHECK_FALSE(load_prepared_package(package.path));
    package.startup = original;
    package.startup.camera = id<AuthoredEntityId>('5');
    package.publish_startup();
    CHECK_FALSE(load_prepared_package(package.path));
    package.startup = original;
    package.publish_startup();
    auto damaged = package.vertex;
    damaged[8] ^= std::byte{1};
    write(package.root / prepared_startup_vertex_path, damaged);
    auto rejected = load_prepared_package(package.path);
    REQUIRE_FALSE(rejected);
    CHECK(rejected.error().message.find("SHA-256") != std::string::npos);
    package.startup.vertex_shader = identity(package.pixel);
    write(package.root / prepared_startup_vertex_path, package.pixel);
    package.publish_startup();
    CHECK_FALSE(load_prepared_package(package.path));
    write(package.root / prepared_startup_vertex_path, package.vertex);
    package.startup = original;
    package.publish_startup();
    REQUIRE(std::filesystem::remove(package.root / prepared_startup_pixel_path));
    CHECK_FALSE(load_prepared_package(package.path));
    write(package.root / prepared_startup_pixel_path, package.pixel);
    std::filesystem::resize_file(package.path, prepared_startup_maximum_bytes + 1);
    CHECK_FALSE(load_prepared_package(package.path));
    CHECK_FALSE(load_prepared_package({}));
    CHECK_FALSE(load_prepared_package(package.root));
}

TEST_CASE("Package launch arguments select complete inventory without overrides",
          "[prepared-package]") {
    std::vector<std::string_view> args{
        "--package", "startup.sharkstart", "--frames", "2", "--validation",
        "off",       "--extent",           "96x80"};
    auto parsed = take(parse_scene_arguments(args));
    CHECK(parsed.package == "startup.sharkstart");
    CHECK_FALSE(parsed.camera);
    CHECK(parsed.content.scene.empty());
    CHECK(parsed.frames == 2);
    for (const auto& [key, value] : std::array<std::pair<std::string_view, std::string_view>, 5>{
             {{"--scene", "scene"},
              {"--mesh", "mesh"},
              {"--vertex-shader", "v"},
              {"--pixel-shader", "p"},
              {"--camera", "10000000-0000-4000-8000-000000000004"}}}) {
        auto conflicting = args;
        conflicting.insert(conflicting.end(), {key, value});
        CHECK_FALSE(parse_scene_arguments(conflicting));
    }
    args.insert(args.end(), {"--package", "other"});
    CHECK_FALSE(parse_scene_arguments(args));
}
