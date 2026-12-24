// Original in-memory fixture for Shark, distributed under the project MIT license.
#include "shark/character_appearance.hpp"

#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <limits>
#include <numbers>

namespace {
using namespace shark;

template <class T> T checked(Result<T> result) {
    if (!result)
        UNSCOPED_INFO(result.error().message);
    REQUIRE(result);
    return std::move(result).value();
}

AssetId asset_id(std::string_view text) {
    return AssetId{checked(StableId::parse(text))};
}

std::shared_ptr<const PreparedAssets> equipment_assets(AssetId id, CharacterTint color) {
    const auto builtins = checked(PreparedAssets::create());
    auto mesh = *checked(builtins->find(builtin_plane_asset_id()));
    mesh.asset = id;
    mesh.meshes.front().primitives.front().material.base_color = color;
    const auto payload = checked(encode_prepared_mesh(mesh));
    const std::array source{PreparedAssetInput{id, payload}};
    return checked(PreparedAssets::create(source));
}

// Source node 8 is a bone at dense index 1, under a nonuniformly scaled
// non-joint parent. Its inverse bind deliberately differs from the rest inverse.
CharacterAsset rig(const PreparedAssets& assets) {
    const auto plane = checked(assets.find(builtin_plane_asset_id()));
    CharacterAsset value{
        {asset_id("a0600000-0000-4000-8000-000000000003"), plane->meshes}, {}, {}, {}, {}};
    value.nodes = {{41, "ancestor"}, {8, "bone", 0}, {1, "mesh", 0, 0, 0}};
    value.nodes[0].local.translation = {10, 20, -4};
    value.nodes[0].local.scale = {2, 1, 3};
    value.nodes[1].local.translation = {1, 2, 1};
    value.nodes[1].local.rotation =
        math::Quat{std::cos(std::numbers::pi / 8.0), 0, 0, std::sin(std::numbers::pi / 8.0)};
    math::Mat4 inverse_bind{1.0};
    inverse_bind[3][0] = -7;
    value.skins = {{0, "skin", 1, {1}, {inverse_bind}}};
    value.meshes.resize(1);
    auto& influences = value.meshes.front().primitives.emplace_back().influences;
    influences.resize(plane->meshes.front().primitives.front().vertices.size(),
                      {{0, 0, 0, 0}, {1, 0, 0, 0}});
    value.clips = {{0,
                    "shift",
                    {{1,
                      CharacterPath::translation,
                      CharacterInterpolation::linear,
                      {{0, {1, 2, 1, 0}}, {2, {5, 2, 1, 0}}}}}}};
    return value;
}

CharacterSocket hand_socket() {
    CharacterSocket socket{10, 8};
    socket.local.translation = {1, -1, 0.5};
    constexpr double half_root = std::numbers::sqrt2 / 2.0;
    socket.local.rotation = math::Quat{half_root, 0, 0, half_root};
    socket.local.scale = {-1, 2, 1};
    return socket;
}

void check_columns(const math::Mat4& actual, const std::array<glm::dvec4, 4>& columns) {
    for (int column = 0; column < 4; ++column) {
        CAPTURE(column);
        CHECK(glm::length(actual[column] - columns[static_cast<std::size_t>(column)]) < 1e-9);
    }
}

} // namespace

TEST_CASE("Equipment sockets follow source bones and retain the full animated affine transform",
          "[character-appearance]") {
    const auto assets = checked(PreparedAssets::create());
    const auto blob = checked(encode_character_asset(rig(*assets)));
    const auto animation =
        checked(CharacterAnimation::create(checked(decode_character_asset(blob))));
    auto animator = checked(CharacterAnimator::create(animation));
    const std::array sockets{hand_socket()};
    auto appearance = checked(CharacterAppearance::create(animation, sockets));
    CHECK(appearance.revision() == 1);
    CHECK(appearance.tint() == character_neutral_tint);
    CHECK(checked(appearance.evaluate(animator)).empty());

    CharacterEquipment item{sockets[0].id, builtin_cube_asset_id()};
    item.local.translation = {1, 2, -1};
    item.local.scale = {0.5, 1, 2};
    item.tint = {0.5F, 1.0F, 0.25F, 0.75F};
    constexpr CharacterTint actor_tint{0.25F, 0.5F, 1.0F, 0.75F};
    REQUIRE(appearance.replace(animator, *assets, std::span{&item, 1}, actor_tint,
                               appearance.revision()));
    REQUIRE(appearance.revision() == 2);
    CHECK(appearance.tint() == actor_tint);

    constexpr double root = std::numbers::sqrt2;
    constexpr double half_root = root / 2.0;
    const auto socket = checked(appearance.socket_pose(animator, sockets[0].id));
    check_columns(socket, {{{root, -half_root, 0, 0},
                            {-2 * root, -2 * half_root, 0, 0},
                            {0, 0, 3, 0},
                            {12 + 2 * root, 22, 0.5, 1}}});
    const auto before = checked(appearance.evaluate(animator));
    REQUIRE(before.size() == 1);
    CHECK(before[0].socket == sockets[0].id);
    CHECK(before[0].asset == checked(assets->find(item.asset)));
    CHECK(before[0].mesh_index == 0);
    CHECK(before[0].tint == item.tint);
    const std::array<glm::dvec4, 4> rest{{{half_root, -0.5 * half_root, 0, 0},
                                          {-2 * root, -2 * half_root, 0, 0},
                                          {0, 0, 6, 0},
                                          {12 - root, 22 - 5 * half_root, -2.5, 1}}};
    check_columns(before[0].item_to_asset, rest);

    REQUIRE(animator.play({0, 0}));
    REQUIRE(animator.advance(0.5));
    const auto after = checked(appearance.evaluate(animator));
    REQUIRE(after.size() == 1);
    auto animated = rest;
    animated[3].x += 2.0;
    check_columns(after[0].item_to_asset, animated);
    check_columns(before[0].item_to_asset, rest);
    CHECK(after[0].asset == before[0].asset);
    CHECK(appearance.revision() == 2);
}

TEST_CASE("Socket definitions reject invalid bones and accept the bounded set of stable IDs",
          "[character-appearance]") {
    const auto assets = checked(PreparedAssets::create());
    const auto animation = checked(CharacterAnimation::create(rig(*assets)));
    auto animator = checked(CharacterAnimator::create(animation));
    std::vector<CharacterSocket> sockets;
    for (std::uint32_t id = 1; id <= character_maximum_sockets; ++id)
        sockets.push_back({id, 8});
    const auto appearance = checked(CharacterAppearance::create(animation, sockets));
    CHECK(appearance.socket_pose(animator, sockets.back().id));
    CHECK_FALSE(appearance.socket_pose(animator, sockets.back().id + 1));
    CHECK_FALSE(CharacterAppearance::create(nullptr, sockets));
    sockets.push_back({sockets.back().id + 1, 8});
    CHECK_FALSE(CharacterAppearance::create(animation, sockets));
    sockets.resize(2);

    SECTION("zero socket ID") {
        sockets[1].id = 0;
    }
    SECTION("duplicate socket ID") {
        sockets[1].id = sockets[0].id;
    }
    SECTION("dense joint index aliases a non-joint source node") {
        sockets[1].source_node = 1;
    }
    SECTION("missing source node") {
        sockets[1].source_node = 42;
    }
    SECTION("singular socket transform") {
        sockets[1].local.scale.x = 0;
    }
    CHECK_FALSE(CharacterAppearance::create(animation, sockets));
}

TEST_CASE("Appearance replacement is revisioned and preserves the live set on rejection",
          "[character-appearance]") {
    const auto assets = checked(PreparedAssets::create());
    const auto original_rig = rig(*assets);
    const auto animation = checked(CharacterAnimation::create(original_rig));
    const auto other_animation = checked(CharacterAnimation::create(original_rig));
    auto animator = checked(CharacterAnimator::create(animation));
    auto other_animator = checked(CharacterAnimator::create(other_animation));
    const std::array sockets{CharacterSocket{21, 8}, hand_socket()};
    auto appearance = checked(CharacterAppearance::create(animation, sockets));
    const auto cube = builtin_cube_asset_id();
    const auto plane = builtin_plane_asset_id();
    const std::array original{CharacterEquipment{21, cube}, CharacterEquipment{10, cube}};
    constexpr CharacterTint actor_tint{1.0F, 0.25F, 1.0F, 1.0F};
    REQUIRE(appearance.replace(animator, *assets, original, actor_tint, 1));
    const auto before = checked(appearance.evaluate(animator));
    REQUIRE(before.size() == 2);
    CHECK(before[0].socket == 10);
    CHECK(before[1].socket == 21);
    CHECK(before[0].asset == before[1].asset);
    CHECK_FALSE(appearance.evaluate(other_animator));
    CHECK_FALSE(appearance.socket_pose(other_animator, 10));
    CHECK_FALSE(appearance.replace(other_animator, *assets, {}, character_neutral_tint, 2));

    std::array replacement{CharacterEquipment{10, plane}, CharacterEquipment{21, cube}};
    auto replacement_tint = character_neutral_tint;
    std::uint64_t expected_revision = 2;
    SECTION("stale revision") {
        expected_revision = 1;
    }
    SECTION("duplicate equipment socket") {
        replacement[1].socket = 10;
    }
    SECTION("unknown equipment socket") {
        replacement[1].socket = 22;
    }
    SECTION("missing mesh asset") {
        replacement[1].asset = original_rig.geometry.asset;
    }
    SECTION("invalid mesh index") {
        replacement[1].mesh_index = 1;
    }
    SECTION("composed item transform overflows") {
        replacement[1].local.scale.z = std::numeric_limits<double>::max();
    }
    SECTION("item tint outside linear unit interval") {
        replacement[1].tint[0] = 1.5F;
    }
    SECTION("nonfinite actor tint") {
        replacement_tint[3] = std::numeric_limits<float>::quiet_NaN();
    }
    CHECK_FALSE(
        appearance.replace(animator, *assets, replacement, replacement_tint, expected_revision));
    CHECK(appearance.revision() == 2);
    CHECK(appearance.tint() == actor_tint);
    const auto after = checked(appearance.evaluate(animator));
    REQUIRE(after.size() == before.size());
    for (std::size_t i = 0; i < after.size(); ++i) {
        CHECK(after[i].socket == before[i].socket);
        CHECK(after[i].asset == before[i].asset);
        CHECK(after[i].item_to_asset == before[i].item_to_asset);
        CHECK(after[i].tint == before[i].tint);
    }
}

TEST_CASE("Replacement and detach preserve old attachment leases while the rig advances",
          "[character-appearance]") {
    const auto item = asset_id("a0600000-0000-4000-8000-000000000004");
    constexpr CharacterTint red{1, 0, 0, 1};
    constexpr CharacterTint green{0, 1, 0, 1};
    auto original_assets = equipment_assets(item, red);
    const auto animation = checked(CharacterAnimation::create(rig(*original_assets)));
    auto animator = checked(CharacterAnimator::create(animation));
    const std::array sockets{hand_socket()};
    auto appearance = checked(CharacterAppearance::create(animation, sockets));
    const std::array loadout{CharacterEquipment{sockets[0].id, item}};
    REQUIRE(appearance.replace(animator, *original_assets, loadout, character_neutral_tint, 1));
    const std::weak_ptr<const PreparedMeshAsset> old_lease = checked(original_assets->find(item));
    original_assets.reset();

    {
        const auto old_poses = checked(appearance.evaluate(animator));
        REQUIRE(old_poses.size() == 1);
        REQUIRE(old_poses[0].asset == old_lease.lock());
        REQUIRE(animator.play({0, 1}));
        const auto incoming_assets = equipment_assets(item, green);
        CHECK(checked(appearance.evaluate(animator)).front().asset == old_lease.lock());
        REQUIRE(appearance.replace(animator, *incoming_assets, loadout, character_neutral_tint, 2));
        const auto current_poses = checked(appearance.evaluate(animator));
        REQUIRE(current_poses.size() == 1);
        CHECK(current_poses[0].asset == checked(incoming_assets->find(item)));
        CHECK(old_poses[0].asset != current_poses[0].asset);
        CHECK(old_poses[0].asset->meshes.front().primitives.front().material.base_color == red);
        CHECK(current_poses[0].asset->meshes.front().primitives.front().material.base_color ==
              green);
        CHECK(std::abs(current_poses[0].item_to_asset[3].x - old_poses[0].item_to_asset[3].x -
                       4.0) < 1e-9);

        REQUIRE(appearance.replace(animator, *incoming_assets, {}, character_neutral_tint, 3));
        CHECK(appearance.revision() == 4);
        CHECK(checked(appearance.evaluate(animator)).empty());
        CHECK(current_poses[0].asset->asset == item);
    }
    CHECK(old_lease.expired());
}

TEST_CASE("A later animated composition failure preserves appearance and earlier observations",
          "[character-appearance]") {
    const auto assets = checked(PreparedAssets::create());
    auto value = rig(*assets);
    value.clips[0].tracks = {{1,
                              CharacterPath::scale,
                              CharacterInterpolation::linear,
                              {{0, {1, 1, 1, 0}}, {2, {1, 1, 2, 0}}}}};
    const auto animation = checked(CharacterAnimation::create(value));
    auto animator = checked(CharacterAnimator::create(animation));
    REQUIRE(animator.play({0, 0}));
    const std::array sockets{hand_socket()};
    auto appearance = checked(CharacterAppearance::create(animation, sockets));
    const auto cube = builtin_cube_asset_id();
    const std::array equipment{
        CharacterEquipment{sockets[0].id, cube},
    };
    auto large = equipment;
    large[0].local.scale.z = 0x1p1022;
    REQUIRE(appearance.replace(animator, *assets, large, character_neutral_tint, 1));
    const auto prior = checked(appearance.evaluate(animator));
    REQUIRE(prior.size() == 1);
    CHECK(prior[0].item_to_asset[2][2] == 0x1.8p1023);

    // The bone and socket themselves still compose. The additional item scale
    // makes their product exceed the representable matrix range at this key.
    REQUIRE(animator.advance(2));
    CHECK(checked(appearance.socket_pose(animator, sockets[0].id))[2][2] == 6);
    CHECK_FALSE(appearance.evaluate(animator));
    CHECK(appearance.revision() == 2);
    CHECK(prior[0].asset == checked(assets->find(cube)));

    REQUIRE(animator.play({0, 0}));
    const auto recovered = checked(appearance.evaluate(animator));
    REQUIRE(recovered.size() == 1);
    CHECK(recovered[0].asset == prior[0].asset);
    CHECK(recovered[0].item_to_asset == prior[0].item_to_asset);
}
