#pragma once

#include "shark/client/character_lod.hpp"

namespace shark::client::detail {
// Characters are ordered by priority. Only a decorative suffix is optional.
struct CharacterPacking {
    CharacterLodLimits limits;
    std::size_t required;
    std::size_t admitted{};
    std::size_t upload_bytes{};
    std::size_t submitted_indices{};
};

[[nodiscard]] Result<SceneViewportRequest>
pack_lod(const RenderScene& scene, const ShaderArtifact& vertex, const ShaderArtifact& pixel,
         const ShaderArtifact& skinned_vertex, std::span<const SceneViewportCharacter> characters,
         CharacterPacking& budget);
} // namespace shark::client::detail
