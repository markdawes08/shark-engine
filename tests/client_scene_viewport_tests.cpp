#include "shark/client/character_lod.hpp"
#include "shark/client/scene_viewport.hpp"

#include "gpu_shader_fixture.hpp"
#include "skinned_shader_fixture.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <limits>
#include <numbers>
#include <string>

namespace {
using namespace shark;
using namespace shark::client;

template <typename T> T take(Result<T> result) {
    if (!result)
        INFO(result.error().message);
    REQUIRE(result);
    return std::move(result).value();
}
template <typename Id> Id id(unsigned value) {
    std::string text = "00000000-0000-4000-8000-000000000000";
    constexpr char digits[] = "0123456789abcdef";
    for (std::size_t i = 0; i < 8; ++i) {
        text[35 - i] = digits[value & 15U];
        value >>= 4U;
    }
    return Id{take(StableId::parse(text))};
}
ShaderArtifact vertex_shader() {
    const auto& words = shark::test::shaders::scene_vs_words;
    return {ShaderStage::vertex, "vsScene", {words.begin(), words.end()}};
}
ShaderArtifact pixel_shader() {
    const auto& words = shark::test::shaders::scene_ps_words;
    return {ShaderStage::pixel, "psScene", {words.begin(), words.end()}};
}
SceneRevision revision(const Scene& owner) {
    const auto stats = take(owner.stats());
    return {stats.instance, stats.revision};
}
EntityHandle add_camera(Scene& scene, bool mirrored = false) {
    EntitySeed seed{id<AuthoredEntityId>(1)};
    seed.camera = Camera{};
    seed.camera->vertical_fov_radians = std::numbers::pi / 2;
    seed.camera->near_clip = 1;
    seed.camera->far_clip = 10;
    if (mirrored)
        seed.transform.scale.x = -1;
    return take(scene.create_entity(seed));
}
PreparedPrimitive triangle(std::array<float, 4> color) {
    PreparedPrimitive primitive;
    for (const auto& position :
         std::array<std::array<float, 3>, 3>{{{-1, -1, 0}, {1, -1, 0}, {0, 1, 0}}}) {
        PreparedVertex vertex;
        vertex.position = position;
        vertex.normal = {0, 0, 1};
        vertex.color = color;
        primitive.vertices.push_back(vertex);
    }
    primitive.indices = {0, 1, 2};
    return primitive;
}
CharacterAsset lod_asset(bool detailed) {
    auto body = triangle({1, 1, 1, 1});
    if (detailed) {
        auto center = body.vertices.front();
        center.position = {0, -1.0F / 3, 0};
        body.vertices.push_back(center);
        body.indices = {0, 1, 3, 1, 2, 3, 2, 0, 3};
    }
    CharacterPrimitive skin;
    skin.influences.resize(body.vertices.size(), {{0, 0, 0, 0}, {1, 0, 0, 0}});
    CharacterAsset rig{{id<AssetId>(detailed ? 60 : 61), {{{body}}}}, {}, {}, {}, {}};
    rig.nodes = {{0, "joint", {}, {}, {}, {}}, {1, "body", {}, 0, 0, {}}};
    rig.skins = {{0, "skin", 0, {0}, {math::Mat4{1.0}}}};
    rig.meshes = {{{std::move(skin)}}};
    rig.clips = {{0,
                  "move",
                  {{0,
                    CharacterPath::translation,
                    CharacterInterpolation::linear,
                    {{0, {0, 0, 0, 0}}, {1, {1, 0, 0, 0}}}}}}};
    return rig;
}
RenderScene lod_scene() {
    const auto owner = take(Scene::create(AuthoredSceneScope{id<SceneId>(5)}));
    const auto camera = add_camera(*owner);
    const auto assets = take(PreparedAssets::create());
    return take(extract_render_scene(*owner, *assets, {camera, revision(*owner), {256, 256}}));
}
struct LodView {
    RenderScene scene = lod_scene();
    std::shared_ptr<const CharacterAnimation> source =
        take(CharacterAnimation::create(lod_asset(true)));
    std::shared_ptr<const CharacterLodMesh> mesh =
        take(CharacterLodMesh::create(source, take(CharacterAnimation::create(lod_asset(false)))));
    CharacterLodViewport view;

    CharacterLodActor actor(std::uint64_t instance, double distance) const {
        CharacterLodActor result{instance, source};
        result.actor_to_scene[3][2] = -distance;
        result.playback = CharacterPlayback{0, 0, CharacterPlaybackMode::loop};
        result.mesh = mesh;
        return result;
    }
    Result<CharacterLodFrame> prepare(std::span<const CharacterLodActor> actors, double seconds = 0,
                                      CharacterLodLimits limits = {}) {
        const auto& words = shark::test::shaders::scene_skinned_vs_words;
        const ShaderArtifact skin{ShaderStage::vertex, "vsSkinned", {words.begin(), words.end()}};
        return view.prepare(scene, vertex_shader(), pixel_shader(), skin, actors, seconds, limits);
    }
};
SceneViewportRequest simple_request() {
    SceneViewportRequest request;
    request.extent = {64, 48};
    request.scene_revision = {123, 4};
    request.origin.generation = 7;
    request.vertices = {
        {{-1, -1, 0}, {1, 0, 0, 1}}, {{1, -1, 0}, {0, 1, 0, 1}}, {{0, 1, 0}, {0, 0, 1, 1}}};
    request.indices = {0, 1, 2};
    SceneViewportDraw draw;
    draw.index_count = 3;
    draw.transform = {1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    request.draws.push_back(draw);
    request.vertex_shader = vertex_shader();
    request.pixel_shader = pixel_shader();
    return request;
}
} // namespace

namespace shark::client::test {
SceneViewportRequest scene_viewport_request_fixture() {
    return simple_request();
}
} // namespace shark::client::test

TEST_CASE("Character mesh LOD preserves the exact rig and each source fan", "[scene-viewport]") {
    auto full = lod_asset(true);
    auto low = lod_asset(false);
    const auto pair = [&] {
        return CharacterLodMesh::create(take(CharacterAnimation::create(full)),
                                        take(CharacterAnimation::create(low)));
    };
    REQUIRE(pair());
    SECTION("no reduction") {
        low = full;
    }
    SECTION("broken fan edge") {
        full.geometry.meshes[0].primitives[0].indices[3] = 0;
    }
    SECTION("center color") {
        full.geometry.meshes[0].primitives[0].vertices[3].color[0] = .9F;
    }
    SECTION("different bind") {
        low.skins[0].inverse_bind_matrices[0][3][1] = .01;
    }
    SECTION("different influence") {
        low.meshes[0].primitives[0].influences[0].weights = {0, 1, 0, 0};
    }
    CHECK_FALSE(pair());
}

TEST_CASE("Projected size selects mesh detail with hysteresis and resident fallback",
          "[scene-viewport]") {
    LodView v;
    const auto at = [&](double distance, double time) {
        return take(v.prepare(std::array{v.actor(1, distance)}, time));
    };
    // FOV 90 degrees, two metres across. Projected extent is 256 / distance.
    CHECK(at(2, 0).request.indices.size() == 9);
    CHECK_FALSE(at(3, .1).decisions.at(0).reduced_mesh);
    const auto distant = at(4, .2);
    CHECK(distant.decisions.at(0).extent_pixels == Catch::Approx(64));
    CHECK(distant.request.indices.size() == 3);
    CHECK(at(3, .3).decisions.at(0).reduced_mesh);
    CHECK_FALSE(at(2.5, .4).decisions.at(0).reduced_mesh);
    const auto reduced =
        take(v.prepare(std::array{v.actor(1, 2.5)}, .5, {.quality = CharacterQuality::reduced}));
    CHECK(reduced.decisions.at(0).reduced_mesh);
    auto missing = v.actor(1, 4);
    missing.mesh.reset();
    CHECK(take(v.prepare(std::array{missing}, .6)).request.indices.size() == 9);
    auto foreign = v.actor(1, 4);
    foreign.rig = take(CharacterAnimation::create(lod_asset(true)));
    CHECK_FALSE(v.prepare(std::array{foreign}, .65));
    auto source = lod_asset(true);
    auto& center = source.geometry.meshes[0].primitives[0].vertices[3];
    SECTION("screen space error") {
        center.position[0] = .05F;
    }
    SECTION("depth error") {
        center.position[2] = .05F;
    }
    auto displaced = v.actor(2, 4);
    displaced.rig = take(CharacterAnimation::create(source));
    displaced.mesh = take(CharacterLodMesh::create(
        displaced.rig, take(CharacterAnimation::create(lod_asset(false)))));
    const auto rejected = take(v.prepare(std::array{displaced}, .7));
    CHECK_FALSE(rejected.decisions.at(0).reduced_mesh);
    CHECK(rejected.request.indices.size() == 9);
}

TEST_CASE("Distant LOD holds only the sampled pose and commits a complete frame",
          "[scene-viewport]") {
    LodView v;
    auto actor = v.actor(1, 8);
    const auto frame = [&](double time, double phase) {
        actor.playback->seconds = phase;
        return take(v.prepare(std::array{actor}, time));
    };
    CHECK(frame(0, .95).evaluated_poses == 1);
    actor.actor_to_scene[3][0] = .25;
    actor.actor_to_scene[3][2] = -6; // Inside the 40..48 px hold band.
    actor.playback->seconds = .6;
    CHECK_FALSE(v.prepare(std::array{actor}, .5, {.upload_bytes = 1}));
    const auto held = frame(.03, .98);
    CHECK(held.evaluated_poses == 0);
    CHECK(held.decisions.at(0).held_pose);
    CHECK(held.decisions[0].pose_age_seconds == Catch::Approx(.03));
    CHECK(held.request.draws.at(0).transform[12] == Catch::Approx(.25));
    CHECK(held.request.skin_palettes.at(0).at(0)[12] == Catch::Approx(.95));
    actor.actor_to_scene[3][2] = -8;
    CHECK(frame(.06, .01).evaluated_poses == 1); // Loop wrap.
    actor.instance = 2;
    CHECK(frame(.07, .02).evaluated_poses == 1);
    CHECK(frame(.18, .05).evaluated_poses == 1);
    CHECK(frame(.19, .2).evaluated_poses == 1);
    actor.actor_to_scene[3][2] = -5;
    CHECK(frame(.2, .21).evaluated_poses == 1);
}

TEST_CASE("LOD uses one pose for equipment, corrections and frustum decisions",
          "[scene-viewport]") {
    LodView v;
    auto actor = v.actor(7, 8);
    auto animator = take(CharacterAnimator::create(actor.rig));
    const std::array sockets{CharacterSocket{1, 0}};
    auto appearance = take(CharacterAppearance::create(actor.rig, sockets));
    auto assets = take(PreparedAssets::create());
    CharacterEquipment gear{1, builtin_cube_asset_id()};
    const auto equip = [&] {
        REQUIRE(appearance.replace(animator, *assets, std::span{&gear, 1}, character_neutral_tint,
                                   appearance.revision()));
        actor.appearance = &appearance;
    };
    equip();
    actor.playback->seconds = .1;
    const auto first = take(v.prepare(std::array{actor}));
    REQUIRE(first.request.draws.size() == 2);
    actor.playback->seconds = .15;
    actor.actor_to_scene[3][0] = 2;
    const auto moved = take(v.prepare(std::array{actor}, .05));
    REQUIRE(moved.decisions.front().held_pose);
    CHECK(moved.request.draws.at(1).transform[12] == Catch::Approx(2.1));
    CHECK(first.request.draws[1].transform[12] == Catch::Approx(.1));
    // Body entirely outside. An updated socket item is still on screen.
    actor.actor_to_scene[3][0] = 11;
    gear.local.translation.x = -11;
    equip();
    const auto edge = take(v.prepare(std::array{actor}, .06));
    REQUIRE(edge.request.draws.size() == 2);
    CHECK_FALSE(edge.decisions.front().held_pose);
    CHECK(edge.request.draws[1].transform[12] == Catch::Approx(.15));
    actor.appearance = nullptr;
    CHECK(take(v.prepare(std::array{actor}, .07)).request.draws.empty());
}

TEST_CASE("Character LOD preserves gameplay visibility under pressure", "[scene-viewport]") {
    LodView v;
    std::array actors{v.actor(1, 8), v.actor(2, 8), v.actor(3, 8), v.actor(4, 8)};
    actors[0].priority = CharacterPriority::decorative;
    actors[2].priority = CharacterPriority::focused;
    actors[3].actor_to_scene[3][0] = 20;
    const auto limited = take(v.prepare(actors, 0, {.visible_actors = 2}));
    REQUIRE(limited.decisions.size() == actors.size());
    CHECK(limited.decisions[0].visibility == CharacterVisibility::over_budget);
    CHECK(limited.decisions[1].reduced_mesh);
    CHECK(limited.decisions[2].visibility == CharacterVisibility::visible);
    CHECK_FALSE(limited.decisions[2].reduced_mesh);
    CHECK(limited.decisions[3].visibility == CharacterVisibility::outside);
    CHECK(limited.submitted_indices == 12);
    CHECK_FALSE(v.prepare(actors, .01, {.visible_actors = 1}));
    const auto capped = take(v.prepare(actors, .01, {.upload_bytes = limited.upload_bytes}));
    CHECK(capped.decisions[0].visibility == CharacterVisibility::over_budget);
    CHECK(capped.request.draws.size() == 2);
    CHECK(capped.upload_bytes == limited.upload_bytes);
    for (auto& actor : actors)
        actor.actor_to_scene[0][0] = actor.actor_to_scene[1][1] = .01;
    const auto tiny = take(v.prepare(actors, .02));
    CHECK(tiny.decisions.at(0).visibility == CharacterVisibility::subpixel);
    CHECK(tiny.decisions.at(1).visibility == CharacterVisibility::visible);
    CHECK(tiny.request.draws.size() == 2);
}

TEST_CASE("LOD does not submit part of an actor when native palette slots run out",
          "[scene-viewport]") {
    LodView v;
    auto many = lod_asset(false);
    for (std::uint32_t i = 1; i < character_maximum_skins; ++i) {
        auto skin = many.skins[0];
        skin.source_skin = i;
        many.skins.push_back(skin);
        many.nodes.push_back({i + 1, "body", {}, 0, i, {}});
    }
    const auto rig = take(CharacterAnimation::create(many));
    std::array actors{v.actor(1, 8), CharacterLodActor{2, rig}, CharacterLodActor{3, rig}};
    for (auto& actor : actors)
        actor.actor_to_scene[3][2] = -8;
    CHECK_FALSE(v.prepare(actors));
    actors.back().priority = CharacterPriority::decorative;
    const auto frame = take(v.prepare(actors));
    CHECK(frame.decisions.at(2).visibility == CharacterVisibility::over_budget);
    CHECK(frame.request.skin_palettes.size() == 65);
    CHECK(frame.request.draws.size() == 65);
    CHECK(frame.submitted_indices == 65 * 3);
    CHECK(frame.request.vertices.size() == 6);
    CHECK(frame.upload_bytes == 6 * (28 + 24 + 4) + 65 * (80 + 64));
}

TEST_CASE("32 distant actors share geometry but charge every draw and retained pose",
          "[scene-viewport]") {
    LodView v;
    std::vector<CharacterLodActor> actors;
    for (std::uint64_t i = 1; i <= 32; ++i)
        actors.push_back(v.actor(i, 8));
    const auto all = take(v.prepare(actors));
    REQUIRE(all.request.draws.size() == 32);
    CHECK(all.request.vertices.size() == 3);
    CHECK(all.request.indices.size() == 3);
    CHECK(all.request.draws.back().first_index == all.request.draws.front().first_index);
    CHECK(all.submitted_indices == 32 * 3);
    CHECK(all.upload_bytes == 3 * (28 + 24 + 4) + 32 * (80 + 64));
    REQUIRE(all.pose_bytes > 0);
    CharacterLodLimits exact{CharacterQuality::standard, 32, all.upload_bytes,
                             all.submitted_indices, all.pose_bytes};
    CHECK(take(v.prepare(actors, .02, exact)).evaluated_poses == 0);
    for (auto* budget : {&exact.upload_bytes, &exact.submitted_indices, &exact.pose_bytes}) {
        --*budget;
        CAPTURE(exact.upload_bytes, exact.submitted_indices, exact.pose_bytes);
        CHECK_FALSE(v.prepare(actors, .03, exact));
        ++*budget;
    }
}

TEST_CASE("Scene viewport owns shared character geometry and separate actor palettes",
          "[scene-viewport]") {
    const auto asset = id<AssetId>(42);
    CharacterAsset rig{{asset, {{{triangle({1, 1, 1, 1})}}}}, {}, {}, {}, {}};
    rig.nodes = {{0, "joint", {}, {}, {}, {}}, {1, "mesh", {}, 0, 0, {}}};
    rig.nodes[1].local.translation.x = 99;
    rig.skins = {{0, "skin", 0, {0}, {math::Mat4{1.0}}}};
    CharacterPrimitive skinning;
    skinning.influences.resize(3, {{0, 0, 0, 0}, {1, 0, 0, 0}});
    rig.meshes = {{{std::move(skinning)}}};
    rig.clips = {{0,
                  "move",
                  {{0,
                    CharacterPath::translation,
                    CharacterInterpolation::linear,
                    {{0, {0, 0, 0, 0}}, {1, {4, 0, 0, 0}}}}}}};
    auto owner = take(Scene::create(AuthoredSceneScope{id<SceneId>(3)}));
    const auto camera = add_camera(*owner);
    const auto assets = take(PreparedAssets::create());
    const auto scene =
        take(extract_render_scene(*owner, *assets, {camera, revision(*owner), {64, 48}}));
    const auto& words = shark::test::shaders::scene_skinned_vs_words;
    const ShaderArtifact skin{ShaderStage::vertex, "vsSkinned", {words.begin(), words.end()}};
    const auto request = [&] {
        const auto animation = take(CharacterAnimation::create(rig));
        const auto first = take(CharacterAnimator::create(animation));
        auto second = take(CharacterAnimator::create(animation));
        REQUIRE(second.play({0, 0.5}));
        math::Mat4 placement{1.0};
        placement[3][2] = -3.0;
        const std::array characters{SceneViewportCharacter{&first, placement},
                                    SceneViewportCharacter{&second, placement}};
        CHECK_FALSE(make_scene_viewport_request(scene, vertex_shader(), pixel_shader(), characters,
                                                vertex_shader()));
        const std::array invalid{SceneViewportCharacter{}};
        CHECK_FALSE(
            make_scene_viewport_request(scene, vertex_shader(), pixel_shader(), invalid, skin));
        const std::vector<SceneViewportCharacter> crowded(scene_viewport_maximum_characters + 1,
                                                          characters.front());
        CHECK_FALSE(
            make_scene_viewport_request(scene, vertex_shader(), pixel_shader(), crowded, skin));
        return take(
            make_scene_viewport_request(scene, vertex_shader(), pixel_shader(), characters, skin));
    }();
    REQUIRE(validate_scene_viewport_request(request));
    REQUIRE(request.draws.size() == 2);
    CHECK(request.vertices.size() == 3);
    CHECK(request.indices.size() == 3);
    CHECK(request.draws[0].first_index == request.draws[1].first_index);
    CHECK(request.draws[0].transform == request.draws[1].transform);
    CHECK(request.draws[0].transform[12] == 0);
    CHECK(request.draws[0].double_sided);
    CHECK(request.draws[0].palette_index == 0);
    CHECK(request.draws[1].palette_index == 1);
    CHECK(request.skin_palettes.at(0).at(0)[12] == 0);
    CHECK(request.skin_palettes.at(1).at(0)[12] == 2);

    auto malformed = request;
    SECTION("every slot including a zero-weight lane must address the submitted palette") {
        malformed.skin_vertices[0].joints[3] = 1;
    }
    SECTION("a skinned range cannot select the rigid pipeline") {
        malformed.draws[0].palette_index.reset();
    }
    SECTION("the request needs one influence row per vertex") {
        malformed.skin_vertices.pop_back();
    }
    SECTION("palette matrix packing must preserve an affine basis") {
        malformed.skin_palettes[0][0][0] = 0.0F;
    }
    SECTION("the total palette inventory is bounded independently of each skin") {
        malformed.skin_palettes.resize(33, std::vector(128, request.skin_palettes[0][0]));
        for (auto& palette : malformed.skin_palettes)
            palette.resize(128, request.skin_palettes[0][0]);
    }
    SECTION("bounds reject unsafe shader intermediates before submission") {
        malformed.skin_palettes[0][0][12] = std::numeric_limits<float>::max();
    }
    CHECK_FALSE(validate_scene_viewport_request(malformed));
}

TEST_CASE("Viewport packs equipped rigid meshes with the active pose and appearance",
          "[scene-viewport]") {
    PreparedPrimitive body = triangle({1, 1, 1, 1});
    body.material.base_color = {0.5F, 0.75F, 1, 0.5F};
    CharacterAsset rig{{id<AssetId>(55), {{{body}}}}, {}, {}, {}, {}};
    rig.nodes = {{4, "joint", {}, {}, {}, {}}, {8, "body", {}, 0, 0, {}}};
    rig.skins = {{0, "skin", 0, {0}, {math::Mat4{1.0}}}};
    CharacterPrimitive skinning;
    skinning.influences.resize(3, {{0, 0, 0, 0}, {1, 0, 0, 0}});
    rig.meshes = {{{std::move(skinning)}}};
    const auto animation = take(CharacterAnimation::create(rig));
    const auto animator = take(CharacterAnimator::create(animation));
    const std::array sockets{CharacterSocket{1, 4}};
    auto appearance = take(CharacterAppearance::create(animation, sockets));
    const auto foreign_animation = take(CharacterAnimation::create(rig));
    auto foreign = take(CharacterAppearance::create(foreign_animation, sockets));

    auto prop = triangle({1, 1, 1, 1});
    prop.material.base_color = {1, 0.5F, 0.25F, 1};
    const auto prop_id = id<AssetId>(56);
    const auto bytes = take(encode_prepared_mesh({prop_id, {{{prop}}}}));
    const std::array inputs{PreparedAssetInput{prop_id, bytes}};
    const auto assets = take(PreparedAssets::create(inputs));
    auto owner = take(Scene::create(AuthoredSceneScope{id<SceneId>(4)}));
    const auto camera = add_camera(*owner);
    EntitySeed prop_seed{id<AuthoredEntityId>(3)};
    prop_seed.transform.translation.z = -4;
    prop_seed.mesh_renderer = MeshRenderer{prop_id};
    REQUIRE(owner->create_entity(prop_seed));
    const auto scene =
        take(extract_render_scene(*owner, *assets, {camera, revision(*owner), {64, 48}}));

    CharacterEquipment item{1, prop_id};
    item.local.scale.x = -1;
    item.local.translation.y = 1;
    item.tint = {0.25F, 0.5F, 1, 0.5F};
    REQUIRE(appearance.replace(animator, *assets, std::span{&item, 1}, {0.5F, 1, 1, 0.5F}, 1));
    math::Mat4 placement{1.0};
    placement[3][2] = -3.0;
    const auto& words = shark::test::shaders::scene_skinned_vs_words;
    const ShaderArtifact skin{ShaderStage::vertex, "vsSkinned", {words.begin(), words.end()}};
    const auto pack = [&](const CharacterAppearance& value) {
        const std::array characters{SceneViewportCharacter{&animator, placement, &value}};
        return make_scene_viewport_request(scene, vertex_shader(), pixel_shader(), characters,
                                           skin);
    };
    CHECK_FALSE(pack(foreign));
    const auto equipped = take(pack(appearance));
    REQUIRE(equipped.draws.size() == 3);
    CHECK(equipped.vertices.size() == 6);
    CHECK(equipped.draws[2].first_index == equipped.draws[0].first_index);
    CHECK(equipped.draws[2].mirrored);
    CHECK_FALSE(equipped.draws[2].palette_index);
    CHECK(equipped.draws[2].transform[13] == -1.0F);
    CHECK(equipped.draws[0].base_color == prop.material.base_color);
    CHECK(equipped.draws[1].base_color == CharacterTint{0.25F, 0.75F, 1, 0.25F});
    CHECK(equipped.draws[2].base_color == CharacterTint{0.25F, 0.25F, 0.25F, 0.5F});
    REQUIRE(appearance.replace(animator, *assets, {}, character_neutral_tint, 2));
    const auto cleared = take(pack(appearance));
    REQUIRE(cleared.draws.size() == 2);
    CHECK(cleared.draws[1].base_color == body.material.base_color);
    CHECK(equipped.draws.size() == 3);
}

TEST_CASE("Scene viewport preparation shares primitive uploads and preserves draw semantics",
          "[scene-viewport]") {
    auto first = triangle({.25F, .5F, .75F, 1});
    first.material.base_color = {.5F, 1, .25F, 1};
    auto second = triangle({1, 0, 0, .5F});
    second.material.base_color = {1, .5F, .75F, .25F};
    second.material.double_sided = true;
    PreparedMeshAsset asset{id<AssetId>(9), {{std::vector{first, second}}}};
    const auto bytes = take(encode_prepared_mesh(asset));
    const std::array inputs{PreparedAssetInput{asset.asset, bytes}};
    const auto assets = take(PreparedAssets::create(inputs));
    const auto scene = take(Scene::create(AuthoredSceneScope{id<SceneId>(1)}));
    const auto camera = add_camera(*scene, true);
    for (unsigned number : {2U, 3U}) {
        EntitySeed entity{id<AuthoredEntityId>(number)};
        entity.transform.translation = {number == 2 ? 0.0 : 2.0, 0, -5};
        entity.transform.scale.x = number == 2 ? 1 : -1;
        entity.mesh_renderer = MeshRenderer{asset.asset};
        static_cast<void>(take(scene->create_entity(entity)));
    }
    const auto before = revision(*scene);
    RenderExtractionOptions options{camera, before, {128, 64}};
    options.origin.world_anchor =
        WorldPosition{id<WorldId>(2), {world_cell_max, -3, 0}, {.25, 1, 0}};
    options.origin.generation = 9;
    const auto extracted = take(extract_render_scene(*scene, *assets, options));
    const auto request =
        take(make_scene_viewport_request(extracted, vertex_shader(), pixel_shader()));
    CHECK(revision(*scene) == before);
    CHECK(request.scene_revision == before);
    CHECK(request.origin == options.origin);
    CHECK(request.extent == WindowExtent{128, 64});
    REQUIRE(request.vertices.size() == 6);
    CHECK(request.indices == std::vector<std::uint32_t>{0, 1, 2, 3, 4, 5});
    REQUIRE(request.draws.size() == 4);
    for (std::size_t i = 0; i < request.draws.size(); ++i) {
        CHECK(request.draws[i].first_index == (i % 2) * 3);
        CHECK(request.draws[i].index_count == 3);
        CHECK(request.draws[i].base_color ==
              (i % 2 == 0 ? first.material.base_color : second.material.base_color));
        CHECK(request.draws[i].double_sided == (i % 2 != 0));
        CHECK(request.draws[i].mirrored == (i < 2));
    }
    CHECK(request.vertices[0].position == first.vertices[0].position);
    CHECK(request.vertices[0].color == first.vertices[0].color);
    CHECK(request.vertices[3].color == second.vertices[0].color);
    // Independent camera/model expectation: mirror-X camera, aspect2, FOV90,
    // near1/far10, model z=-5. Projection Y has already been flipped once.
    CHECK(request.draws[0].transform[0] == Catch::Approx(-.5));
    CHECK(request.draws[0].transform[5] == Catch::Approx(-1));
    CHECK(request.draws[0].transform[10] == Catch::Approx(-10.0 / 9.0));
    CHECK(request.draws[0].transform[14] == Catch::Approx(40.0 / 9.0));
    CHECK(request.draws[0].transform[15] == Catch::Approx(5));
    CHECK(request.draws[2].transform[0] == Catch::Approx(.5));
    CHECK(request.draws[2].transform[12] == Catch::Approx(-1));
    REQUIRE(validate_scene_viewport_request(request));
}

TEST_CASE("Play HUD fits full scores and simultaneous messages across resizes",
          "[scene-viewport]") {
    const auto scene = take(Scene::create(AuthoredSceneScope{id<SceneId>(1)}));
    const auto camera = add_camera(*scene);
    const auto assets = take(PreparedAssets::create());
    const auto before = revision(*scene);
    const PlayHud all{std::numeric_limits<std::int32_t>::min(), true, true, true};
    const auto pack = [&](WindowExtent extent, PlayHud hud) {
        const auto snapshot = take(
            extract_render_scene(*scene, *assets, {camera, before, {extent.width, extent.height}}));
        return take(make_play_viewport_request(snapshot, vertex_shader(), pixel_shader(), hud));
    };
    CHECK(pack({128, 80}, {}).draws.empty());
    CHECK(pack({63, 120}, all).draws.empty());
    CHECK(pack({640, 1}, all).draws.empty());
    for (WindowExtent extent : {WindowExtent{64, 64},
                                {96, 80},
                                {112, 64},
                                {320, 180},
                                {801, 603},
                                {64, 2048},
                                {2048, 64},
                                {2048, 2048}}) {
        CAPTURE(extent.width, extent.height);
        const auto hud = pack(extent, all);
        REQUIRE(hud.draws.size() == 1);
        CHECK(hud.draws.front().hud);
        CHECK(hud.scene_revision == before);
        REQUIRE(validate_scene_viewport_request(hud));
        // Backings are at least 13 pixels high. Even at 2048 pixels
        // the R key's dark glyph runs are at most 12 pixels high.
        const auto ink = hud.vertices.front().color;
        std::vector<std::pair<float, float>> panels;
        for (std::size_t i = 0; i < hud.vertices.size(); i += 4) {
            const auto& p = hud.vertices[i].position;
            const auto& q = hud.vertices[i + 2].position;
            REQUIRE(
                (-1 <= p[0] && p[0] < q[0] && q[0] <= 1 && -1 <= p[1] && p[1] < q[1] && q[1] <= 1));
            if (hud.vertices[i].color == ink &&
                (q[1] - p[1]) * static_cast<float>(extent.height) > 25.0F)
                panels.emplace_back(p[1], q[1]);
        }
        REQUIRE(panels.size() == 3);
        std::sort(panels.begin(), panels.end());
        CHECK(panels[0].second <= panels[1].first);
        CHECK(panels[1].second <= panels[2].first);
    }
    auto hud = pack({640, 480}, {0});
    REQUIRE(hud.draws.size() == 1);
    hud.draws.push_back(hud.draws.front());
    CHECK_FALSE(validate_scene_viewport_request(hud));
    hud.draws.pop_back();
    hud.draws.front().transform[12] = 1;
    CHECK_FALSE(validate_scene_viewport_request(hud));
    CHECK(revision(*scene) == before);
}

TEST_CASE("Scene viewport preparation supports empty clears and rejects unrepresentable matrices",
          "[scene-viewport]") {
    const auto scene = take(Scene::create(AuthoredSceneScope{id<SceneId>(1)}));
    const auto camera = add_camera(*scene);
    const auto assets = take(PreparedAssets::create());
    auto extracted =
        take(extract_render_scene(*scene, *assets, {camera, revision(*scene), {2048, 1}}));
    const auto empty =
        take(make_scene_viewport_request(extracted, vertex_shader(), pixel_shader()));
    CHECK(empty.vertices.empty());
    CHECK(empty.indices.empty());
    CHECK(empty.draws.empty());
    REQUIRE(validate_scene_viewport_request(empty));
    EntitySeed entity{id<AuthoredEntityId>(2)};
    entity.transform.translation.z = -5;
    entity.mesh_renderer = MeshRenderer{builtin_cube_asset_id()};
    static_cast<void>(take(scene->create_entity(entity)));
    auto value = take(scene->entity_state(camera)).camera.value();
    SECTION("finite double overflows float") {
        value.vertical_fov_radians = 1e-40;
    }
    SECTION("finite double narrows to a GPU denormal") {
        value.projection = CameraProjection::orthographic;
        value.orthographic_height = 1e40;
    }
    SECTION("finite double narrows to zero") {
        value.projection = CameraProjection::orthographic;
        value.orthographic_height = 1e100;
    }
    SECTION("float projection collapses the finite far plane") {
        value.far_clip = 33554432;
    }
    SECTION("float projection retains a finite but materially shifted far plane") {
        value.near_clip = .01;
        value.far_clip = 60000;
    }
    REQUIRE(scene->set_camera(camera, value));
    RenderExtractionOptions options{camera, revision(*scene), {64, 64}};
    options.frustum_culling = false;
    extracted = take(extract_render_scene(*scene, *assets, options));
    REQUIRE(extracted.records().size() == 1);
    const auto before = revision(*scene);
    const auto result = make_scene_viewport_request(extracted, vertex_shader(), pixel_shader());
    REQUIRE_FALSE(result);
    CHECK(result.error().code == ErrorCode::invalid_argument);
    CHECK_FALSE(result.error().context.operation.empty());
    CHECK(revision(*scene) == before);
}

TEST_CASE("Scene viewport validates mutable geometry draw ranges and finite values",
          "[scene-viewport]") {
    auto request = simple_request();
    REQUIRE(validate_scene_viewport_request(request));
    SECTION("unused vertices in empty request") {
        request.draws.clear();
    }
    SECTION("too few vertices") {
        request.vertices.pop_back();
    }
    SECTION("incomplete index triangle") {
        request.indices.pop_back();
    }
    SECTION("index beyond vertex storage") {
        request.indices[0] = 3;
    }
    SECTION("empty draw") {
        request.draws[0].index_count = 0;
    }
    SECTION("draw starts inside triangle") {
        request.draws[0].first_index = 1;
    }
    SECTION("draw extends beyond uploaded indices") {
        request.draws[0].index_count = 6;
    }
    SECTION("draw range overflow") {
        request.draws[0].first_index = std::numeric_limits<std::uint32_t>::max();
    }
    SECTION("position outside render range") {
        request.vertices[0].position[0] = 65537;
    }
    SECTION("nonfinite vertex") {
        request.vertices[0].position[0] = std::numeric_limits<float>::quiet_NaN();
    }
    SECTION("color outside factor range") {
        request.vertices[0].color[0] = -1;
    }
    SECTION("nonfinite color") {
        request.vertices[0].color[0] = std::numeric_limits<float>::infinity();
    }
    SECTION("base factor outside range") {
        request.draws[0].base_color[0] = 2;
    }
    SECTION("nonfinite transform") {
        request.draws[0].transform[0] = std::numeric_limits<float>::infinity();
    }
    SECTION("denormal transform") {
        request.draws[0].transform[0] = std::numeric_limits<float>::denorm_min();
    }
    SECTION("finite coefficients overflow shader dot products") {
        request.draws[0].transform[0] = std::numeric_limits<float>::max();
        request.draws[0].transform[4] = std::numeric_limits<float>::max();
    }
    REQUIRE_FALSE(validate_scene_viewport_request(request));
}

TEST_CASE("Scene viewport preparation charges every primitive before draw publication",
          "[scene-viewport]") {
    PreparedMeshAsset asset{id<AssetId>(9),
                            {{std::vector<PreparedPrimitive>(scene_viewport_maximum_draws + 1,
                                                             triangle({1, 1, 1, 1}))}}};
    const auto bytes = take(encode_prepared_mesh(asset));
    const std::array inputs{PreparedAssetInput{asset.asset, bytes}};
    const auto assets = take(PreparedAssets::create(inputs));
    const auto scene = take(Scene::create(AuthoredSceneScope{id<SceneId>(1)}));
    const auto camera = add_camera(*scene);
    EntitySeed entity{id<AuthoredEntityId>(2)};
    entity.transform.translation.z = -5;
    entity.mesh_renderer = MeshRenderer{asset.asset};
    static_cast<void>(take(scene->create_entity(entity)));
    const auto before = revision(*scene);
    const auto extracted = take(extract_render_scene(*scene, *assets, {camera, before, {64, 64}}));
    REQUIRE(extracted.records().size() == 1);
    REQUIRE_FALSE(make_scene_viewport_request(extracted, vertex_shader(), pixel_shader()));
    CHECK(revision(*scene) == before);

    auto request = simple_request();
    request.extent = {scene_viewport_maximum_extent, scene_viewport_maximum_extent};
    const auto draw = request.draws.front();
    request.draws.resize(scene_viewport_maximum_draws, draw);
    REQUIRE(validate_scene_viewport_request(request));
}

TEST_CASE("Scene viewport enforces metadata shader selection and admission budgets",
          "[scene-viewport]") {
    auto request = simple_request();
    SECTION("zero extent") {
        request.extent.width = 0;
    }
    SECTION("excess extent") {
        request.extent.height = scene_viewport_maximum_extent + 1;
    }
    SECTION("foreign unbound scene identity") {
        request.scene_revision.scene_instance = 0;
    }
    SECTION("origin generation") {
        request.origin.generation = 0;
    }
    SECTION("origin finite offset") {
        request.origin.scene_local_offset.x = std::numeric_limits<double>::infinity();
    }
    SECTION("global anchor normalization") {
        request.origin.world_anchor = WorldPosition{id<WorldId>(2), {}, {1024, 0, 0}};
    }
    SECTION("shader stages") {
        request.pixel_shader = vertex_shader();
    }
    SECTION("cube shader cannot be selected for scene draws") {
        const auto& words = shark::test::shaders::vs_words;
        request.vertex_shader = {ShaderStage::vertex, "vsMain", {words.begin(), words.end()}};
    }
    SECTION("mutated artifact") {
        request.vertex_shader.words[0] = 0;
    }
    SECTION("draw budget") {
        request.draws.resize(scene_viewport_maximum_draws + 1, request.draws.front());
    }
    SECTION("vertex budget") {
        request.vertices.resize(scene_viewport_maximum_vertices + 1);
    }
    SECTION("index budget") {
        request.indices.resize(scene_viewport_maximum_indices + 1);
    }
    SECTION("shared ranges still charge every submitted index") {
        request.indices.resize(scene_viewport_maximum_indices, 0);
        auto draw = request.draws.front();
        draw.index_count = static_cast<std::uint32_t>(scene_viewport_maximum_indices);
        request.draws.assign(4, draw);
        REQUIRE(validate_scene_viewport_request(request));
        request.draws.push_back(draw);
    }
    REQUIRE_FALSE(validate_scene_viewport_request(request));
}
