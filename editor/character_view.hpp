#pragma once

#include <shark/client/character_lod.hpp>
#include <shark/tools/character_presentation.hpp>

namespace shark::editor {

// The Editor and terminal capture use the same single-pose view. Each explicit
// refresh starts from the saved clip phase, with no history from another rig.
inline Result<client::CharacterLodFrame> character_view(const RenderScene& scene,
                                                        const client::ShaderArtifact& vertex,
                                                        const client::ShaderArtifact& pixel,
                                                        const client::ShaderArtifact& skinned,
                                                        const tools::CharacterPresentation& view) {
    client::CharacterLodActor actor{1, view.rig, view.actor_to_scene, view.playback,
                                    &view.appearance};
    if (view.coarse) {
        auto mesh = client::CharacterLodMesh::create(view.rig, view.coarse);
        if (!mesh)
            return std::move(mesh).error();
        actor.mesh = std::move(mesh).value();
    } else {
        actor.priority = client::CharacterPriority::focused;
    }
    client::CharacterLodLimits limits;
    if (view.detail == tools::CharacterDetail::reduced)
        limits.quality = client::CharacterQuality::reduced;
    client::CharacterLodViewport viewport;
    return viewport.prepare(scene, vertex, pixel, skinned, std::span{&actor, 1}, 0, limits);
}
} // namespace shark::editor
