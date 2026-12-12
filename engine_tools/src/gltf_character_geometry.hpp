#pragma once

#include "shark/tools/gltf_character.hpp"

namespace shark::tools::detail {

[[nodiscard]] Result<CharacterAsset> convert_character_source(const GltfSourceInput& input,
                                                              AssetId asset,
                                                              const GltfGeometrySettings& settings,
                                                              GltfAsset* appearance);
[[nodiscard]] Result<PreparedMeshAsset>
prepare_gltf_geometry(AssetId asset, const GltfGeometry& geometry, const GltfMaterials& materials);

} // namespace shark::tools::detail
