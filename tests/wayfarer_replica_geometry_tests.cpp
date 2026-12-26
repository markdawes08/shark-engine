#include "../games/wayfarer/client/src/replica_geometry.hpp"
#include "../games/wayfarer/client/src/replica_sampling.hpp"
#include "gpu_shader_fixture.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

namespace {
using namespace shark;
using namespace shark::client;
using namespace shark::net;
using shark::wayfarer::detail::append_replica_geometry;

template <typename T> T replica_test_take(Result<T> result) {
    if (!result)
        UNSCOPED_INFO(result.error().message);
    REQUIRE(result);
    return std::move(result).value();
}

RenderScene replica_test_scene() {
    const auto scene_id =
        SceneId{replica_test_take(StableId::parse("10000000-0000-4000-8000-000000000001"))};
    const auto camera_id = AuthoredEntityId{
        replica_test_take(StableId::parse("10000000-0000-4000-8000-000000000002"))};
    const auto owner = replica_test_take(Scene::create(AuthoredSceneScope{scene_id}));
    EntitySeed seed{camera_id};
    seed.camera = Camera{};
    const auto camera = replica_test_take(owner->create_entity(seed));
    const auto stats = replica_test_take(owner->stats());
    const auto assets = replica_test_take(PreparedAssets::create());
    return replica_test_take(extract_render_scene(
        *owner, *assets, {camera, {stats.instance, stats.revision}, {320, 180}, {{3, 1, -2}, 1}}));
}

SceneViewportRequest replica_test_request(const RenderScene& scene) {
    const auto& vertex = shark::test::shaders::scene_vs_words;
    const auto& pixel = shark::test::shaders::scene_ps_words;
    return replica_test_take(make_scene_viewport_request(
        scene, {ShaderStage::vertex, "vsScene", {vertex.begin(), vertex.end()}},
        {ShaderStage::pixel, "psScene", {pixel.begin(), pixel.end()}}));
}
} // namespace

TEST_CASE("Replica proxies retain the full affine pose and render origin",
          "[wayfarer-hud-layout]") {
    const auto scene = replica_test_scene();
    auto request = replica_test_request(scene);
    const auto original_vertices = request.vertices.size();
    const auto original_draws = request.draws.size();
    const ReplicatedPose pose{{2, .25, .5, 7, -.5, 1.5, .75, 4, .2, .3, 1, -5}};
    const ReplicaPresentationSnapshot snapshot{{}, 1, true, false, {{ReplicaId{1}, pose}}};
    REQUIRE(append_replica_geometry(request, scene, snapshot));
    REQUIRE(request.vertices.size() == original_vertices + 8);
    REQUIRE(request.draws.size() == original_draws + 1);
    REQUIRE(validate_scene_viewport_request(request));
    const auto& matrix = request.draws.back().transform;
    // Independent row-major affine columns after subtracting the scene origin.
    const double world[4][4] = {{2, -.5, .2, 0}, {.25, 1.5, .3, 0}, {.5, .75, 1, 0}, {4, 3, -3, 1}};
    for (int column = 0; column < 4; ++column)
        for (int row = 0; row < 4; ++row) {
            double expected = 0;
            for (int k = 0; k < 4; ++k)
                expected += scene.camera().view_projection[k][row] * world[column][k];
            CHECK(matrix[static_cast<std::size_t>(column * 4 + row)] ==
                  Catch::Approx(expected).margin(0.00001));
        }
}

TEST_CASE("Replica proxies use the current baseline and reject excess capacity",
          "[wayfarer-hud-layout]") {
    const auto scene = replica_test_scene();
    auto request = replica_test_request(scene);
    const auto original_vertices = request.vertices.size();
    const auto original_indices = request.indices.size();
    const auto original_draws = request.draws.size();
    ReplicaPresentationSnapshot snapshot{{}, 0, false, false, {{ReplicaId{1}, {}}}};
    REQUIRE(append_replica_geometry(request, scene, snapshot));
    CHECK(request.vertices.size() == original_vertices);
    snapshot.has_baseline = true;
    snapshot.entities.clear(); // A current empty baseline or despawn displays nothing.
    REQUIRE(append_replica_geometry(request, scene, snapshot));
    CHECK(request.draws.size() == original_draws);
    snapshot.entities.resize(replication_max_entities + 1, ReplicaEntity{ReplicaId{1}, {}});
    CHECK_FALSE(append_replica_geometry(request, scene, snapshot));
    CHECK(request.vertices.size() == original_vertices);
    CHECK(request.indices.size() == original_indices);
    CHECK(request.draws.size() == original_draws);
    snapshot.entities.resize(1);
    request.vertices.resize(scene_viewport_maximum_vertices);
    CHECK_FALSE(append_replica_geometry(request, scene, snapshot));
    CHECK(request.vertices.size() == scene_viewport_maximum_vertices);
    CHECK(request.indices.size() == original_indices);
    CHECK(request.draws.size() == original_draws);
}

TEST_CASE("Replica interpolation retains its endpoint rebuild until installation",
          "[wayfarer-hud-layout]") {
    using namespace std::chrono_literals;
    shark::wayfarer::detail::ReplicaSamplingWindow sampling;
    CHECK_FALSE(sampling.pending());
    sampling.changed(1s);
    REQUIRE(sampling.pending());
    sampling.installed(1050ms);
    CHECK(sampling.pending());
    // A newer change extends the window. No elapsed time alone clears it,
    // so an iconified viewport can install the endpoint after restoration.
    sampling.changed(1080ms);
    sampling.installed(1100ms);
    CHECK(sampling.pending());
    sampling.installed(1180ms);
    CHECK_FALSE(sampling.pending());
    sampling.changed(2s);
    sampling.clear();
    CHECK_FALSE(sampling.pending());
}
