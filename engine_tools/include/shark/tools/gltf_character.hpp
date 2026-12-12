#pragma once

#include "shark/character_asset.hpp"
#include "shark/tools/gltf_asset.hpp"

namespace shark::tools {

// The Tools view retains the material, texture and source correspondence used
// in authoring. Only the character value crosses the Core preparation boundary.
struct GltfCharacterAsset {
    CharacterAsset character;
    GltfAsset appearance;
};

[[nodiscard]] Result<CharacterAsset>
convert_gltf_character(const GltfSourceInput& input, AssetId asset,
                       const GltfGeometrySettings& settings = {});
[[nodiscard]] Result<GltfCharacterAsset>
decode_gltf_character_asset(std::span<const std::byte> payload, std::stop_token stop = {});
[[nodiscard]] Result<std::vector<std::byte>>
prepare_character_asset(AssetId asset, std::span<const std::byte> cached_gltf_character_payload);

// Explicit client character import using the same logical path, scene and
// direct resource alias settings as GltfAssetImporter.
class GltfCharacterImporter final : public AssetImporter {
  public:
    [[nodiscard]] const AssetImporterInfo& info() const noexcept override;
    [[nodiscard]] Result<std::string> normalize_settings(std::string_view json) const override;
    [[nodiscard]] Result<std::vector<std::byte>> import(const AssetImportInput& input) override;
    [[nodiscard]] Result<void> validate_payload(const AssetArtifact& artifact) const override;
};

} // namespace shark::tools
