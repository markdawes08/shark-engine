// Original in-memory fixture for Shark, distributed under the project MIT license.
#include "shark/character_animation.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <numbers>
#include <utility>

namespace {
using namespace shark;

template <class T> T checked(Result<T> result) {
    if (!result)
        UNSCOPED_INFO(result.error().message);
    REQUIRE(result);
    return std::move(result).value();
}

math::Mat4 affine(math::Vec3 x, math::Vec3 y, math::Vec3 translation) {
    return {
        glm::dvec4{x, 0.0}, glm::dvec4{y, 0.0}, {0.0, 0.0, 1.0, 0.0}, glm::dvec4{translation, 1.0}};
}

void check_matrix(const math::Mat4& actual, const math::Mat4& expected) {
    for (int column = 0; column < 4; ++column)
        for (int row = 0; row < 4; ++row) {
            CAPTURE(column, row);
            CHECK(std::abs(actual[column][row] - expected[column][row]) < 1e-6);
        }
}

CharacterAsset rig() {
    const auto id = AssetId{checked(StableId::parse("a0600000-0000-4000-8000-000000000002"))};
    const auto prepared = checked(PreparedAssets::create());
    const auto plane = checked(prepared->find(builtin_plane_asset_id()));
    CharacterAsset asset{{id, plane->meshes}, {}, {}, {}, {}};
    asset.geometry.meshes.push_back(plane->meshes.front());
    asset.nodes = {{4, "ancestor", {}, {}, {}, {}},  {1, "root joint", 0, {}, {}, {}},
                   {3, "tip joint", 1, {}, {}, {}},  {0, "body", 0, 0, 0, {}},
                   {2, "second body", {}, 0, 0, {}}, {5, "rigid prop", 2, 1, {}, {}}};
    constexpr auto half_root = std::numbers::sqrt2 / 2.0;
    asset.nodes[0].local.translation = {10.0, 1.0, 0.0};
    asset.nodes[0].local.rotation = math::Quat{half_root, 0.0, 0.0, half_root};
    asset.nodes[0].local.scale = {2.0, 1.0, 1.0};
    asset.nodes[1].local.translation = {2.0, 0.0, 0.0};
    asset.nodes[2].local.translation = {0.0, 3.0, 0.0};
    asset.nodes[3].local.translation = {0.0, 1.0, 0.0};
    asset.nodes[4].local.translation = {6.0, 1.0, 0.0};
    asset.nodes[4].local.scale = {2.0, 3.0, 1.0};
    asset.nodes[5].local.translation = {1.0, 0.0, 0.0};
    asset.skins = {
        {0,
         "skin",
         1,
         {2, 1},
         {affine({1, 0, 0}, {0, 1, 0}, {1, -2, 0}), affine({0.5, 0, 0}, {0, 1, 0}, {0, 1, 0})}}};
    asset.meshes.resize(2);
    for (auto& mesh : asset.meshes)
        mesh.primitives.resize(1);
    asset.meshes[0].primitives[0].influences.assign(
        asset.geometry.meshes[0].primitives[0].vertices.size(), {{0, 1, 0, 0}, {.25F, .75F, 0, 0}});

    const auto half_root_float = static_cast<float>(half_root);
    asset.clips = {
        {8,
         "first",
         {{1,
           CharacterPath::translation,
           CharacterInterpolation::linear,
           {{.5F, {2, 0, 0, 0}}, {2.5F, {6, 0, 0, 0}}}},
          {2,
           CharacterPath::rotation,
           CharacterInterpolation::linear,
           {{.5F, {0, 0, 0, 1}}, {2.5F, {0, 0, -half_root_float, -half_root_float}}}},
          {2,
           CharacterPath::scale,
           CharacterInterpolation::step,
           {{1, {1, 1, 1, 0}}, {2, {2, 1, 1, 0}}, {3, {3, 1, 1, 0}}}}}},
        {3,
         "second",
         {{1,
           CharacterPath::translation,
           CharacterInterpolation::linear,
           {{0, {10, 0, 0, 0}}, {4, {18, 0, 0, 0}}}},
          {2,
           CharacterPath::scale,
           CharacterInterpolation::linear,
           {{0, {1, 1, 1, 0}}, {4, {5, 1, 1, 0}}}}}},
        {5,
         "reflection",
         {{2,
           CharacterPath::scale,
           CharacterInterpolation::step,
           {{0, {1, 1, 1, 0}}, {1, {-1, 1, 1, 0}}, {3, {-1, 1, 1, 0}}}}}},
        {7,
         "still",
         {{1, CharacterPath::translation, CharacterInterpolation::step, {{0, {20, 0, 0, 0}}}}}}};
    return asset;
}
} // namespace

TEST_CASE("Reloaded characters compose rest nodes and a palette in skin joint order",
          "[character-animation]") {
    const auto payload = checked(encode_character_asset(rig()));
    const auto asset = checked(decode_character_asset(payload));
    const auto animation = checked(CharacterAnimation::create(asset));
    const auto& pose = animation->rest_pose();
    REQUIRE(pose.locals.size() == 6);
    REQUIRE(pose.node_to_asset.size() == 6);
    CHECK(pose.locals[2].translation == math::Vec3{0, 3, 0});
    check_matrix(pose.node_to_asset[2], affine({0, 2, 0}, {-1, 0, 0}, {7, 5, 0}));
    check_matrix(pose.node_to_asset[3], affine({0, 2, 0}, {-1, 0, 0}, {9, 1, 0}));
    check_matrix(pose.node_to_asset[4], affine({2, 0, 0}, {0, 3, 0}, {6, 1, 0}));
    check_matrix(pose.node_to_asset[5], affine({0, 2, 0}, {-1, 0, 0}, {7, 7, 0}));
    // The two mesh instances reference the same skin. Neither instance is
    // folded into the palette. Its first slot addresses the tip joint.
    REQUIRE(pose.skin_palettes.size() == 1);
    REQUIRE(pose.skin_palettes[0].size() == 2);
    check_matrix(pose.skin_palettes[0][0], affine({0, 2, 0}, {-1, 0, 0}, {9, 7, 0}));
    check_matrix(pose.skin_palettes[0][1], affine({0, 1, 0}, {-1, 0, 0}, {9, 5, 0}));

    // The prepared owner works even when a rig has no clips.
    auto bare = asset;
    bare.clips.clear();
    const auto rest_only = checked(CharacterAnimation::create(bare));
    CHECK(rest_only->rest_pose().locals == pose.locals);
    CHECK_FALSE(rest_only->sample({0, 0}));
}

TEST_CASE("Sampling clamps individual tracks and follows the shortest quaternion arc",
          "[character-animation]") {
    const auto animation = checked(CharacterAnimation::create(rig()));
    CHECK(checked(animation->clip_duration(0)) == 3.0);
    CHECK(checked(animation->clip_duration(3)) == 0.0);
    CHECK_FALSE(animation->clip_duration(4));
    const auto before = checked(animation->sample({0, .25}));
    CHECK(before.locals[1].translation.x == 2.0);
    CHECK(before.locals[2].scale.x == 1.0);
    const auto halfway = checked(animation->sample({0, 1.5}));
    CHECK(halfway.locals[1].translation.x == 4.0);
    CHECK(halfway.locals[2].translation == math::Vec3{0, 3, 0});
    CHECK(halfway.locals[2].scale == math::Vec3{1, 1, 1});
    constexpr auto s = std::numbers::sqrt2 / 2.0;
    check_matrix(halfway.node_to_asset[2], affine({-s, 2 * s, 0}, {-s, -2 * s, 0}, {7, 9, 0}));
    check_matrix(halfway.skin_palettes[0][0],
                 affine({-s, 2 * s, 0}, {-s, -2 * s, 0}, {7 + s, 9 + 6 * s, 0}));
    const auto just_before = checked(animation->sample({0, std::nextafter(2.0, 0.0)}));
    CHECK(just_before.locals[2].scale.x == 1.0);
    CHECK(checked(animation->sample({0, 2.0})).locals[2].scale.x == 2.0);
    const auto end = checked(animation->sample({0, 100.0}));
    CHECK(end.locals[1].translation.x == 6.0);
    CHECK(end.locals[2].scale.x == 3.0);

    const auto wrapped = checked(animation->sample({0, 7.5, CharacterPlaybackMode::loop}));
    CHECK(wrapped.locals == halfway.locals);
    const auto seam = checked(animation->sample({0, 3.0, CharacterPlaybackMode::loop}));
    CHECK(seam.locals == before.locals);
    const auto still = checked(animation->sample({3, 100.0, CharacterPlaybackMode::loop}));
    CHECK(still.locals[1].translation.x == 20.0);

    auto animator = checked(CharacterAnimator::create(animation));
    REQUIRE(animator.play({1, .5, CharacterPlaybackMode::loop}));
    // A step of 2^53 seconds is a whole number of four-second loops.
    // Adding it to the current phase before reduction would lose the .5.
    REQUIRE(animator.advance(0x1p53));
    REQUIRE(animator.playback());
    CHECK(animator.playback()->seconds == .5);
    CHECK(animator.pose().locals[1].translation.x == 11.0);
}

TEST_CASE("Crossfades advance both clips and freeze the visible pose when interrupted",
          "[character-animation]") {
    const auto animation = checked(CharacterAnimation::create(rig()));
    auto animator = checked(CharacterAnimator::create(animation));
    CHECK_FALSE(animator.playback());
    CHECK(animator.pose().locals == animation->rest_pose().locals);
    REQUIRE(animator.play({0, .5}));
    REQUIRE(animator.play({1, 1}, 2.0));
    CHECK(animator.transitioning());
    CHECK(animator.pose().locals[1].translation.x == 2.0);
    REQUIRE(animator.advance(1.0));
    REQUIRE(animator.playback());
    CHECK(animator.playback()->clip == 1);
    CHECK(animator.playback()->seconds == 2.0);
    CHECK(animator.pose().locals[1].translation.x == 9.0);
    CHECK(animator.pose().locals[2].scale.x == 2.0);
    CHECK(std::abs(animator.pose().locals[2].rotation.z - std::sin(std::numbers::pi / 16.0)) <
          1e-6);

    REQUIRE(animator.play({3, 0}, 2.0));
    CHECK(animator.pose().locals[1].translation.x == 9.0);
    REQUIRE(animator.advance(.5));
    CHECK(animator.pose().locals[1].translation.x == 11.75);
    REQUIRE(animator.advance(2.0));
    CHECK_FALSE(animator.transitioning());
    CHECK(animator.pose().locals == checked(animation->sample({3, 0})).locals);

    // A fade from rest blends the same local TRS as a fade from a frozen pose.
    auto fresh = checked(CharacterAnimator::create(animation));
    REQUIRE(fresh.play({3, 0}, 2.0));
    REQUIRE(fresh.advance(1.0));
    CHECK(fresh.pose().locals[1].translation.x == 11.0);

    // Re-adding the rounded remaining time can land one ULP below duration.
    constexpr double duration = 1558.6204359611386;
    constexpr double elapsed = 302.5572870750017;
    REQUIRE(fresh.play({1, 0}, duration));
    REQUIRE(fresh.advance(elapsed));
    CHECK(fresh.transitioning());
    REQUIRE(fresh.advance(duration - elapsed));
    CHECK_FALSE(fresh.transitioning());
    CHECK(fresh.pose().locals[2].scale.x == 5.0);
}

TEST_CASE("Rejected playback and signed-scale blends keep the last complete pose",
          "[character-animation]") {
    const auto animation = checked(CharacterAnimation::create(rig()));
    constexpr auto infinity = std::numeric_limits<double>::infinity();
    constexpr auto nan = std::numeric_limits<double>::quiet_NaN();
    CHECK_FALSE(animation->sample({4, 0}));
    CHECK_FALSE(animation->sample({0, -1}));
    CHECK_FALSE(animation->sample({0, infinity}));
    CHECK_FALSE(animation->sample({0, nan}));
    CHECK_FALSE(animation->sample({0, 0, static_cast<CharacterPlaybackMode>(9)}));

    auto animator = checked(CharacterAnimator::create(animation));
    REQUIRE(animator.play({0, 0}));
    const auto original = animator.pose();
    CHECK_FALSE(animator.play({4, 0}));
    CHECK_FALSE(animator.play({2, 1}, 2.0));
    CHECK_FALSE(animator.play({1, 0}, infinity));
    CHECK_FALSE(animator.play({1, 0}, -1.0));
    CHECK_FALSE(animator.play({1, 0}, character_maximum_duration_seconds + 1.0));
    CHECK(animator.pose().locals == original.locals);
    REQUIRE(animator.playback());
    CHECK(animator.playback()->clip == 0);
    CHECK_FALSE(animator.transitioning());

    // The destination starts with a compatible scale, then uses STEP to
    // reflect the joint. There is no nonsingular linear blend across signs.
    REQUIRE(animator.play({2, .5}, 2.0));
    CHECK_FALSE(animator.advance(.5));
    CHECK_FALSE(animator.advance(-1.0));
    CHECK_FALSE(animator.advance(nan));
    CHECK(animator.transitioning());
    REQUIRE(animator.playback());
    CHECK(animator.playback()->seconds == .5);
    CHECK(animator.pose().locals == original.locals);
    CHECK(animator.pose().node_to_asset == original.node_to_asset);
    CHECK(animator.pose().skin_palettes == original.skin_palettes);

    REQUIRE(animator.advance(2.0));
    CHECK_FALSE(animator.transitioning());
    CHECK(animator.pose().locals[2].scale.x == -1.0);
    REQUIRE(animator.playback());
    CHECK(animator.playback()->seconds == 2.5);
}

TEST_CASE("A finite sampled transform can fail when composing an ill-conditioned hierarchy",
          "[character-animation]") {
    auto asset = rig();
    asset.nodes[0].local.translation = {0, 0, 0};
    asset.nodes[0].local.rotation = math::Quat{1.0, 0.0, 0.0, 0.0};
    asset.nodes[0].local.scale.x = 0x1p46;
    const auto animation = checked(CharacterAnimation::create(asset));
    auto animator = checked(CharacterAnimator::create(animation));
    REQUIRE(animator.play({0, 0}));
    const auto previous = animator.pose();
    // At 45 degrees the two normalized basis columns become nearly parallel
    // after multiplication by the parent with an extreme scale on one axis.
    CHECK_FALSE(animation->sample({0, 1.5}));
    CHECK_FALSE(animator.advance(1.5));
    REQUIRE(animator.playback());
    CHECK(animator.playback()->seconds == 0.0);
    CHECK(animator.pose().locals == previous.locals);
    CHECK(animator.pose().node_to_asset == previous.node_to_asset);
    CHECK(animator.pose().skin_palettes == previous.skin_palettes);
    REQUIRE(animator.advance(.25));
    CHECK(animator.playback()->seconds == .25);
}
