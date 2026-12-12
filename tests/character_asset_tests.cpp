// Original in-memory fixtures for Shark, distributed under the project MIT license.
#include "shark/character_asset.hpp"
#include "shark/content_digest.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>

namespace {
using namespace shark;

template <class T> T checked(Result<T> result) {
    if (!result)
        UNSCOPED_INFO(result.error().message);
    REQUIRE(result);
    return std::move(result).value();
}

CharacterAsset character() {
    const auto id = AssetId{checked(StableId::parse("a0600000-0000-4000-8000-000000000001"))};
    const auto assets = checked(PreparedAssets::create());
    const auto plane = checked(assets->find(builtin_plane_asset_id()));
    CharacterAsset result{{id, plane->meshes}, {}, {}, {}, {}};
    result.nodes = {
        {2, "root", {}, {}, {}, {}}, {1, "joint", 0, {}, {}, {}}, {0, "body", {}, 0, 0, {}}};
    result.nodes[1].local.rotation = math::Quat{0.7, 0.1, -0.2, 0.3};
    result.skins = {{0, "skin", 0, {1, 0}, {math::Mat4{1.0}, math::Mat4{1.0}}}};
    result.meshes.resize(1);
    result.meshes[0].primitives.resize(1);
    result.meshes[0].primitives[0].influences.assign(4, {{0, 1, 0, 0}, {.25F, .75F, 0, 0}});
    result.clips = {{9,
                     "clip",
                     {{1,
                       CharacterPath::translation,
                       CharacterInterpolation::linear,
                       {{0, {1, 0, 0, 0}}, {1, {0, 2, 3, 0}}}}}}};
    return result;
}

void repair_digest(std::vector<std::byte>& payload) {
    const auto hash = checked(sha256(std::span<const std::byte>{payload}.subspan(44)));
    std::copy(hash.bytes.begin(), hash.bytes.end(), payload.begin() + 12);
}
} // namespace

TEST_CASE("Character bytes preserve canonical local rotations and reject rehashed invalid data",
          "[gltf-character]") {
    auto original = character();
    const auto encoded = checked(encode_character_asset(original));
    const auto loaded = checked(decode_character_asset(encoded));
    original.nodes[1].local = checked(canonicalize_transform(original.nodes[1].local));
    CHECK(loaded == original);
    CHECK(checked(encode_character_asset(loaded)) == encoded);
    CHECK_FALSE(decode_prepared_mesh(encoded));
    auto invalid = encoded;
    invalid[8] = std::byte{2};
    CHECK_FALSE(decode_character_asset(invalid));
    invalid = encoded;
    invalid.back() ^= std::byte{1};
    CHECK_FALSE(decode_character_asset(invalid));
    // The final xyzw key is a translation. Rehashing its nonzero padding
    // exercises semantic validation independently of envelope integrity.
    repair_digest(invalid);
    CHECK_FALSE(decode_character_asset(invalid));
    invalid = encoded;
    const auto mesh_size = checked(encode_prepared_mesh(original.geometry)).size();
    const auto nodes = 44 + 4 + mesh_size;
    REQUIRE(invalid.at(nodes) == std::byte{3});
    invalid[nodes + 3] = std::byte{1};
    repair_digest(invalid);
    CHECK_FALSE(decode_character_asset(invalid));
    invalid = encoded;
    invalid[48 + 44] ^= std::byte{1};
    repair_digest(invalid);
    CHECK_FALSE(decode_character_asset(invalid));
    invalid = encoded;
    invalid.push_back(std::byte{0});
    repair_digest(invalid);
    CHECK_FALSE(decode_character_asset(invalid));
}

TEST_CASE("Character graph and shared geometry retain checked instance palettes",
          "[gltf-character]") {
    auto asset = character();
    asset.nodes.push_back({3, "second body", {}, 0, 1, {}});
    asset.skins.push_back({1, "alternate", {}, {0}, {math::Mat4{1.0}}});
    CHECK_FALSE(validate_character_asset(asset));
    auto& vertices = asset.meshes.front().primitives.front().influences;
    for (auto& vertex : vertices)
        vertex = {{0, 0, 0, 0}, {1, 0, 0, 0}};
    REQUIRE(validate_character_asset(asset));
    vertices.front().joints.back() = 1;
    CHECK_FALSE(validate_character_asset(asset));
    vertices.front().joints.back() = 0;
    asset.nodes.back().skin.reset();
    CHECK_FALSE(validate_character_asset(asset));
    asset.nodes.back().skin = 1;
    asset.skins[0].skeleton = 1;
    CHECK_FALSE(validate_character_asset(asset));
    asset.skins[0].skeleton.reset();
    asset.nodes[1].parent.reset();
    CHECK_FALSE(validate_character_asset(asset));
    asset.nodes[1].parent = 2;
    CHECK_FALSE(validate_character_asset(asset));
}

TEST_CASE("Character tracks retain signed step scales and bound their aggregate wire size",
          "[gltf-character]") {
    auto asset = character();
    auto& track = asset.clips[0].tracks[0];
    track.path = CharacterPath::scale;
    track.keys = {{0, {1, 1, 1, 0}}, {1, {-1, 2, 3, 0}}};
    CHECK_FALSE(validate_character_asset(asset));
    track.interpolation = CharacterInterpolation::step;
    REQUIRE(validate_character_asset(asset));
    track.keys.clear();
    for (std::size_t i = 0; i < character_maximum_keys; ++i)
        track.keys.push_back({static_cast<float>(i) / 32.0F, {1, 1, 1, 0}});
    REQUIRE(validate_character_asset(asset));
    track.keys.push_back({3000, {1, 1, 1, 0}});
    CHECK_FALSE(validate_character_asset(asset));
    track.keys.pop_back();
    for (std::uint32_t i = 3; i < character_maximum_nodes; ++i)
        asset.nodes.push_back({i, std::string(character_maximum_name_bytes, 'a'), 0, {}, {}, {}});
    REQUIRE(validate_character_asset(asset));
    CHECK_FALSE(encode_character_asset(asset));
}
