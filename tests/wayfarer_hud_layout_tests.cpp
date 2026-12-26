#include <shark/wayfarer/hud_viewport.hpp>

#include "gpu_shader_fixture.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>

namespace {
using namespace shark;
using namespace shark::client;
using namespace shark::net;
using namespace shark::wayfarer;

template <class Id> Id identity(char suffix) {
    return Id{StableId::parse(std::string{"10203040-5060-4070-8080-00000000000"} + suffix).value()};
}

ConnectedHudSnapshot display() {
    CombatState state{identity<SessionId>('1'),
                      1,
                      identity<CombatStreamId>('2'),
                      7,
                      identity<CombatTargetId>('3'),
                      100,
                      0,
                      0,
                      {},
                      {},
                      {}};
    return {HudConnection::connected, state, false, {}, {}, {}, {}, false, {}};
}

bool same_vertices(const SceneViewportRequest& a, const SceneViewportRequest& b) {
    return a.vertices.size() == b.vertices.size() &&
           std::equal(a.vertices.begin(), a.vertices.end(), b.vertices.begin(),
                      [](const auto& x, const auto& y) {
                          return x.position == y.position && x.color == y.color;
                      });
}
} // namespace

TEST_CASE("Connected HUD appends a clipped depth-free overlay to the viewport",
          "[wayfarer-hud-layout]") {
    const auto state = display();
    for (const auto extent :
         {WindowExtent{64, 64}, WindowExtent{1920, 1080}, WindowExtent{2048, 2048}}) {
        SceneViewportRequest request;
        request.extent = extent;
        request.scene_revision = {123, 4};
        request.origin.generation = 7;
        const auto& vs = shark::test::shaders::scene_vs_words;
        const auto& ps = shark::test::shaders::scene_ps_words;
        request.vertex_shader = {ShaderStage::vertex, "vsScene", {vs.begin(), vs.end()}};
        request.pixel_shader = {ShaderStage::pixel, "psScene", {ps.begin(), ps.end()}};
        REQUIRE(append_connected_hud(request, state));
        REQUIRE(validate_scene_viewport_request(request));
        REQUIRE(request.draws.size() == 1);
        CHECK(request.draws.back().hud);
        CHECK(request.draws.back().double_sided);
        CHECK_FALSE(request.draws.back().palette_index);
        CHECK(request.draws.back().first_index == 0);
        CHECK(request.draws.back().index_count == request.indices.size());
        REQUIRE_FALSE(request.vertices.empty());
        if (extent.width == 1920) {
            // Four-pixel glyphs remain readable without covering the full viewport.
            CHECK(request.vertices[1].position[0] > -0.71F);
            CHECK(request.vertices[1].position[0] < -0.70F);
        }
        REQUIRE(request.indices.size() % 6 == 0);
        for (const auto& vertex : request.vertices) {
            CHECK(vertex.position[0] >= -1.0F);
            CHECK(vertex.position[0] <= 1.0F);
            CHECK(vertex.position[1] >= -1.0F);
            CHECK(vertex.position[1] <= 1.0F);
            CHECK(vertex.position[2] == 0.0F);
        }
        CHECK(std::ranges::all_of(request.indices,
                                  [&](auto i) { return i < request.vertices.size(); }));
    }
}

TEST_CASE("Connected HUD distinguishes recovery pending actions and quest progress",
          "[wayfarer-hud-layout]") {
    auto state = display();
    SceneViewportRequest normal;
    normal.extent = {240, 120};
    REQUIRE(append_connected_hud(normal, state));
    state.connection = HudConnection::recovering;
    state.pending_action = 1;
    state.selected = CombatTargetState{identity<CombatTargetId>('4'), 20, 0};
    state.quests =
        HudQuestObservation{state.confirmed.session, 1, state.confirmed.stream,
                            state.confirmed.self,    2, {{identity<QuestId>('5'), 2, 5, false}}};
    SceneViewportRequest changed;
    changed.extent = normal.extent;
    REQUIRE(append_connected_hud(changed, state));
    CHECK_FALSE(same_vertices(normal, changed));
    state.quests->quests.front().defeats = 3;
    SceneViewportRequest progress;
    progress.extent = normal.extent;
    REQUIRE(append_connected_hud(progress, state));
    CHECK_FALSE(same_vertices(changed, progress));
}

TEST_CASE("Connected HUD preserves prior request on small views and rejected work",
          "[wayfarer-hud-layout]") {
    const auto state = display();
    SceneViewportRequest empty;
    empty.extent = {32, 32};
    REQUIRE(append_connected_hud(empty, state));
    CHECK(empty.vertices.empty());
    CHECK(empty.indices.empty());
    CHECK(empty.draws.empty());
    empty.extent = {0, 64};
    CHECK_FALSE(append_connected_hud(empty, state));
    CHECK(empty.vertices.empty());
    empty.extent = {2049, 64};
    CHECK_FALSE(append_connected_hud(empty, state));
    CHECK(empty.vertices.empty());

    SceneViewportRequest full;
    full.extent = {64, 64};
    full.vertices.resize(scene_viewport_maximum_vertices);
    CHECK_FALSE(append_connected_hud(full, state));
    CHECK(full.vertices.size() == scene_viewport_maximum_vertices);
    CHECK(full.indices.empty());
    CHECK(full.draws.empty());

    SceneViewportRequest request;
    request.extent = {64, 64};
    REQUIRE(append_connected_hud(request, state));
    const auto original = request;
    CHECK_FALSE(append_connected_hud(request, state));
    CHECK(same_vertices(request, original));
    CHECK(request.indices == original.indices);
    CHECK(request.draws.size() == original.draws.size());
}

TEST_CASE("Connected HUD extends rigid rows without changing skinned scene inputs",
          "[wayfarer-hud-layout]") {
    SceneViewportRequest request;
    request.extent = {128, 96};
    request.vertices.resize(3);
    request.vertices.front().position = {0.2F, 0.3F, 0.4F};
    request.skin_vertices.resize(3);
    request.indices = {0, 1, 2};
    SceneViewportDraw original;
    original.index_count = 3;
    request.draws.push_back(original);
    REQUIRE(append_connected_hud(request, display()));
    CHECK(request.skin_vertices.size() == request.vertices.size());
    CHECK(request.skin_vertices[0] == SceneViewportSkinVertex{});
    CHECK(request.vertices[0].position == std::array<float, 3>{0.2F, 0.3F, 0.4F});
    CHECK(request.indices[0] == 0);
    CHECK(request.indices[1] == 1);
    CHECK(request.indices[2] == 2);
    REQUIRE(request.draws.size() == 2);
    CHECK(request.draws[0].index_count == 3);
    CHECK(request.draws[1].first_index == 3);
    CHECK(request.draws[1].hud);
}
