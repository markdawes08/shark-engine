#pragma once

#include "shark/prepared_assets.hpp"
#include "shark/transform.hpp"

#include <optional>
#include <string>

namespace shark {

inline constexpr std::uint32_t character_asset_version = 1;
inline constexpr std::size_t character_maximum_nodes = 4096;
inline constexpr std::size_t character_maximum_skins = 64;
inline constexpr std::size_t character_maximum_joints = 128;
inline constexpr std::size_t character_maximum_clips = 64;
inline constexpr std::size_t character_maximum_tracks = 4096;
inline constexpr std::size_t character_maximum_keys = 65536;
inline constexpr std::size_t character_maximum_name_bytes = 256;
inline constexpr float character_maximum_duration_seconds = 3600.0F;
inline constexpr std::size_t character_maximum_payload_bytes = 2 * 1024 * 1024;
inline constexpr std::size_t character_maximum_decoded_bytes = 16 * 1024 * 1024;

// References are dense indices in this asset. The source_* values retain
// original source correspondence and never identify live simulation objects.
struct CharacterNode {
    std::uint32_t source_node{};
    std::string name;
    std::optional<std::uint32_t> parent{};
    std::optional<std::uint32_t> mesh{};
    std::optional<std::uint32_t> skin{};
    Transform local{};
    bool operator==(const CharacterNode&) const = default;
};
struct CharacterSkin {
    std::uint32_t source_skin{};
    std::string name;
    std::optional<std::uint32_t> skeleton{};
    std::vector<std::uint32_t> joints;
    std::vector<math::Mat4> inverse_bind_matrices;
    bool operator==(const CharacterSkin&) const = default;
};
struct CharacterInfluence {
    // Indices address the joint palette of the skin bound on a mesh instance.
    std::array<std::uint16_t, 4> joints{};
    std::array<float, 4> weights{};
    bool operator==(const CharacterInfluence&) const = default;
};
struct CharacterPrimitive {
    // One entry per final mesh vertex, or empty for rigid geometry.
    std::vector<CharacterInfluence> influences;
    bool operator==(const CharacterPrimitive&) const = default;
};
struct CharacterMesh {
    std::vector<CharacterPrimitive> primitives;
    bool operator==(const CharacterMesh&) const = default;
};
enum class CharacterPath : std::uint8_t { translation, rotation, scale };
enum class CharacterInterpolation : std::uint8_t { step, linear };
struct CharacterKey {
    float time{};
    // Seconds from clip start. Rotations are xyzw, other channels are xyz0.
    std::array<float, 4> value{};
    bool operator==(const CharacterKey&) const = default;
};
struct CharacterTrack {
    std::uint32_t node{};
    CharacterPath path{};
    CharacterInterpolation interpolation{};
    std::vector<CharacterKey> keys;
    bool operator==(const CharacterTrack&) const = default;
};
struct CharacterClip {
    std::uint32_t source_animation{};
    std::string name;
    std::vector<CharacterTrack> tracks;
    bool operator==(const CharacterClip&) const = default;
};
struct CharacterAsset {
    PreparedMeshAsset geometry;
    std::vector<CharacterNode> nodes;
    std::vector<CharacterSkin> skins;
    std::vector<CharacterMesh> meshes;
    std::vector<CharacterClip> clips;
    bool operator==(const CharacterAsset&) const = default;
};

// Owned CPU values and independently versioned development bytes. The nested
// prepared mesh carries the asset identity. No source importer is needed here.
[[nodiscard]] Result<void> validate_character_asset(const CharacterAsset& asset);
[[nodiscard]] Result<std::vector<std::byte>> encode_character_asset(const CharacterAsset& asset);
[[nodiscard]] Result<CharacterAsset> decode_character_asset(std::span<const std::byte> payload);

} // namespace shark
