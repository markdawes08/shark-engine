#include "shark/client/character_lod_mesh.hpp"

#include <cmath>
#include <new>
#include <span>
#include <utility>

namespace shark::client {
namespace {
Error failure(const char* message, ErrorCode code = ErrorCode::invalid_argument) {
    return {code, message, {.operation = "graphics.character.lod-mesh"}};
}

// Each coarse triangle matches a consecutive source fan (a,b,m), (b,c,m),
// (c,a,m). Index values may differ between assets after vertex splitting.
bool matches_fans(const PreparedPrimitive& source, const CharacterPrimitive& source_skin,
                  const PreparedPrimitive& reduced, const CharacterPrimitive& reduced_skin) {
    if (source.indices.size() != 3 * reduced.indices.size() ||
        reduced.vertices.size() > source.vertices.size())
        return false;
    for (std::size_t i = 0; i < reduced.indices.size(); i += 3) {
        const auto fan = std::span{source.indices}.subspan(3 * i, 9);
        const auto m = fan[2];
        for (std::size_t j = 0; j < 3; ++j) {
            const auto a = fan[3 * j];
            const auto b = fan[3 * ((j + 1) % 3)];
            const auto corner = reduced.indices[i + j];
            if (a == b || a == m || fan[3 * j + 1] != b || fan[3 * j + 2] != m ||
                corner == reduced.indices[i + (j + 1) % 3] ||
                source.vertices[a] != reduced.vertices[corner] ||
                (!source_skin.influences.empty() &&
                 source_skin.influences[a] != reduced_skin.influences[corner]))
                return false;
        }
        // Position error depends on the displayed pose and camera. Color is
        // invariant and can be checked once against the coarse centroid.
        for (std::size_t channel = 0; channel < 4; ++channel) {
            const auto color = [&](std::size_t index) -> double {
                return source.vertices[fan[index]].color[channel];
            };
            if (std::abs(color(2) - (color(0) + color(3) + color(6)) / 3.0) > 1e-5)
                return false;
        }
    }
    return true;
}
} // namespace

CharacterLodMesh::CharacterLodMesh(std::shared_ptr<const CharacterAnimation> source,
                                   std::shared_ptr<const CharacterAnimation> reduced)
    : source_(std::move(source)), reduced_(std::move(reduced)) {}

Result<std::shared_ptr<const CharacterLodMesh>>
CharacterLodMesh::create(std::shared_ptr<const CharacterAnimation> source,
                         std::shared_ptr<const CharacterAnimation> reduced) {
    if (!source || !reduced)
        return failure("Character LOD requires two prepared assets");
    const auto& full = source->asset();
    const auto& low = reduced->asset();
    if (full.nodes != low.nodes || full.skins != low.skins ||
        full.meshes.size() != low.meshes.size())
        return failure("Character LOD must preserve the source rig and mesh bindings");
    bool simplified = false;
    for (std::size_t i = 0; i < full.meshes.size(); ++i) {
        const auto& before = full.geometry.meshes[i].primitives;
        const auto& after = low.geometry.meshes[i].primitives;
        if (before.size() != after.size())
            return failure("Character LOD must preserve mesh primitives");
        for (std::size_t j = 0; j < before.size(); ++j) {
            const auto& original = full.meshes[i].primitives[j];
            const auto& replacement = low.meshes[i].primitives[j];
            if (before[j] == after[j] && original == replacement)
                continue;
            if (before[j].material != after[j].material ||
                !matches_fans(before[j], original, after[j], replacement))
                return failure("Character LOD must preserve materials and collapse complete fans");
            simplified = true;
        }
    }
    if (!simplified)
        return failure("Character LOD must reduce the triangle count");
    try {
        return std::shared_ptr<const CharacterLodMesh>{
            new const CharacterLodMesh{std::move(source), std::move(reduced)}};
    } catch (const std::bad_alloc&) {
        return failure("Character LOD allocation failed", ErrorCode::execution_failed);
    }
}

const CharacterAnimation& CharacterLodMesh::source() const noexcept {
    return *source_;
}

const CharacterAnimation& CharacterLodMesh::reduced() const noexcept {
    return *reduced_;
}

} // namespace shark::client
