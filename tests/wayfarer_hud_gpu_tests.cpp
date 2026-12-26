#include "gpu_shader_fixture.hpp"

#include <shark/client/graphics.hpp>
#include <shark/wayfarer/hud_viewport.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>

namespace {
using namespace shark;
using namespace shark::client;
using namespace shark::net;
using namespace shark::wayfarer;

template <class T> T take(Result<T> result) {
    if (!result)
        UNSCOPED_INFO(result.error().message);
    REQUIRE(result);
    return std::move(result).value();
}
template <class Id> Id identity(char suffix) {
    return Id{take(StableId::parse(std::string{"10203040-5060-4070-8080-00000000000"} + suffix))};
}
std::string environment(const char* key) {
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

template <class T> void save(const std::filesystem::path& path, const std::vector<T>& data) {
    std::ofstream output(path, std::ios::binary);
    REQUIRE(output);
    output.write(reinterpret_cast<const char*>(data.data()),
                 static_cast<std::streamsize>(data.size() * sizeof(T)));
    REQUIRE(output);
}
} // namespace

TEST_CASE("Connected HUD renders over the scene without changing depth", "[wayfarer-hud-gpu]") {
    const auto uuid = environment("SHARK_TEST_GPU_UUID");
    const auto output = environment("SHARK_TEST_GPU_OUT");
    REQUIRE_FALSE(uuid.empty());
    REQUIRE_FALSE(output.empty());
    GraphicsConfig config;
    config.adapter_uuid = uuid;
    config.validation = GraphicsValidation::required;
    config.window = {"Wayfarer HUD offscreen", {160, 120}, false, false};
    auto graphics = take(GraphicsDevice::create(config));
    CHECK(take(graphics->adapter()).uuid == uuid);

    SceneViewportRequest request;
    request.extent = {160, 120};
    request.scene_revision = {123, 4};
    request.origin.generation = 7;
    request.vertices = {{{-1, -1, 0.5F}, {1, 0, 0, 1}},
                        {{1, -1, 0.5F}, {0, 1, 0, 1}},
                        {{0, 1, 0.5F}, {0, 0, 1, 1}}};
    request.indices = {0, 1, 2};
    SceneViewportDraw draw;
    draw.index_count = 3;
    draw.double_sided = true;
    draw.transform = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    request.draws.push_back(draw);
    const auto& vs = shark::test::shaders::scene_vs_words;
    const auto& ps = shark::test::shaders::scene_ps_words;
    request.vertex_shader = {ShaderStage::vertex, "vsScene", {vs.begin(), vs.end()}};
    request.pixel_shader = {ShaderStage::pixel, "psScene", {ps.begin(), ps.end()}};
    const auto baseline = take(graphics->render_scene_offscreen(request));
    REQUIRE(std::ranges::any_of(baseline.pixels.depth, [](float z) { return z < 1; }));
    const CombatState state{identity<SessionId>('1'),
                            1,
                            identity<CombatStreamId>('2'),
                            7,
                            identity<CombatTargetId>('3'),
                            79,
                            0,
                            0,
                            {},
                            {},
                            {}};
    const ConnectedHudSnapshot hud{
        HudConnection::connected, state, false, {}, {}, 1, {}, false, {}};
    REQUIRE(append_connected_hud(request, hud));
    const auto overlaid = take(graphics->render_scene_offscreen(request));
    CHECK(overlaid.pixels.depth == baseline.pixels.depth);
    CHECK(overlaid.pixels.rgba8 != baseline.pixels.rgba8);
    CHECK(overlaid.draw_count == baseline.draw_count + 1);
    const auto output_path = std::filesystem::path{output};
    std::filesystem::create_directories(output_path);
    save(output_path / "base.rgba8", baseline.pixels.rgba8);
    save(output_path / "base.depth32", baseline.pixels.depth);
    save(output_path / "hud.rgba8", overlaid.pixels.rgba8);
    save(output_path / "hud.depth32", overlaid.pixels.depth);
    REQUIRE(graphics->close());
    const auto diagnostics = take(graphics->diagnostics());
    CHECK(diagnostics.warnings == 0);
    CHECK(diagnostics.errors == 0);
    CHECK(diagnostics.dropped == 0);
}
