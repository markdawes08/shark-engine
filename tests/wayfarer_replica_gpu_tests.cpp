#include "../games/wayfarer/client/src/replica_geometry.hpp"
#include "gpu_shader_fixture.hpp"

#include <shark/client/graphics.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <string>
#include <utility>

namespace {
using namespace shark;
using namespace shark::client;
using namespace shark::net;
using shark::wayfarer::detail::append_replica_geometry;

template <typename T> T replica_gpu_take(Result<T> result) {
    if (!result)
        UNSCOPED_INFO(result.error().message);
    REQUIRE(result);
    return std::move(result).value();
}

std::string replica_gpu_environment(const char* key) {
#ifdef _WIN32
    char* value = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&value, &size, key) || !value)
        return {};
    std::string result{value};
    std::free(value);
    return result;
#else
    const char* value = std::getenv(key);
    return value ? std::string{value} : std::string{};
#endif
}

template <typename T>
void replica_gpu_save(const std::filesystem::path& path, const std::vector<T>& data) {
    std::ofstream output(path, std::ios::binary);
    REQUIRE(output);
    output.write(reinterpret_cast<const char*>(data.data()),
                 static_cast<std::streamsize>(data.size() * sizeof(T)));
    REQUIRE(output);
}

RenderScene replica_gpu_scene() {
    const auto scene_id =
        SceneId{replica_gpu_take(StableId::parse("10000000-0000-4000-8000-000000000001"))};
    const auto camera_id =
        AuthoredEntityId{replica_gpu_take(StableId::parse("10000000-0000-4000-8000-000000000002"))};
    const auto owner = replica_gpu_take(Scene::create(AuthoredSceneScope{scene_id}));
    EntitySeed seed{camera_id};
    seed.camera = Camera{};
    seed.camera->vertical_fov_radians = std::numbers::pi / 2;
    seed.camera->near_clip = 1;
    seed.camera->far_clip = 10;
    const auto camera = replica_gpu_take(owner->create_entity(seed));
    const auto stats = replica_gpu_take(owner->stats());
    const auto assets = replica_gpu_take(PreparedAssets::create());
    return replica_gpu_take(extract_render_scene(
        *owner, *assets, {camera, {stats.instance, stats.revision}, {160, 120}}));
}
} // namespace

TEST_CASE("Replica proxies produce visible scene color and depth", "[wayfarer-replica-gpu]") {
    const auto uuid = replica_gpu_environment("SHARK_TEST_GPU_UUID");
    const auto output = replica_gpu_environment("SHARK_TEST_GPU_OUT");
    REQUIRE_FALSE(uuid.empty());
    REQUIRE_FALSE(output.empty());
    GraphicsConfig config;
    config.adapter_uuid = uuid;
    config.validation = GraphicsValidation::required;
    config.window = {"Wayfarer replica offscreen", {160, 120}, false, false};
    auto graphics = replica_gpu_take(GraphicsDevice::create(config));
    CHECK(replica_gpu_take(graphics->adapter()).uuid == uuid);

    const auto scene = replica_gpu_scene();
    const auto& vs = shark::test::shaders::scene_vs_words;
    const auto& ps = shark::test::shaders::scene_ps_words;
    auto request = replica_gpu_take(
        make_scene_viewport_request(scene, {ShaderStage::vertex, "vsScene", {vs.begin(), vs.end()}},
                                    {ShaderStage::pixel, "psScene", {ps.begin(), ps.end()}}));
    const auto baseline = replica_gpu_take(graphics->render_scene_offscreen(request));
    const ReplicatedPose pose{{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, -3}};
    const ReplicaPresentationSnapshot replicas{{}, 1, true, false, {{ReplicaId{1}, pose}}};
    REQUIRE(append_replica_geometry(request, scene, replicas));
    REQUIRE(validate_scene_viewport_request(request));
    const auto visible = replica_gpu_take(graphics->render_scene_offscreen(request));
    CHECK(visible.draw_count == baseline.draw_count + 1);
    CHECK(visible.pixels.rgba8 != baseline.pixels.rgba8);
    REQUIRE(visible.pixels.depth.size() == baseline.pixels.depth.size());
    CHECK(std::ranges::any_of(visible.pixels.depth, [](float depth) { return depth < 1.0F; }));
    CHECK(visible.pixels.depth != baseline.pixels.depth);

    const auto path = std::filesystem::path{output};
    std::filesystem::create_directories(path);
    replica_gpu_save(path / "replica-base.rgba8", baseline.pixels.rgba8);
    replica_gpu_save(path / "replica-base.depth32", baseline.pixels.depth);
    replica_gpu_save(path / "replica-visible.rgba8", visible.pixels.rgba8);
    replica_gpu_save(path / "replica-visible.depth32", visible.pixels.depth);
    REQUIRE(graphics->close());
    const auto diagnostics = replica_gpu_take(graphics->diagnostics());
    CHECK(diagnostics.warnings == 0);
    CHECK(diagnostics.errors == 0);
    CHECK(diagnostics.dropped == 0);
}
