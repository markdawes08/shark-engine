#pragma once

#include "shark/character_appearance.hpp"
#include "shark/client/gpu_resources.hpp"
#include "shark/play_hud.hpp"
#include "shark/scene_render.hpp"

namespace shark::client {

class CharacterLodMesh;

inline constexpr std::uint32_t scene_viewport_maximum_extent = 2048;
inline constexpr std::size_t scene_viewport_maximum_draws = 4096;
inline constexpr std::size_t scene_viewport_maximum_vertices = 262144;
inline constexpr std::size_t scene_viewport_maximum_indices = 786432;
inline constexpr std::size_t scene_viewport_maximum_submitted_indices = 3'145'728;
inline constexpr std::size_t scene_viewport_maximum_characters = 64;
inline constexpr std::size_t scene_viewport_maximum_skin_palettes = 128;
inline constexpr std::size_t scene_viewport_maximum_joint_matrices = 4096;
inline constexpr double scene_viewport_clip_absolute_tolerance = 1e-6;
inline constexpr double scene_viewport_clip_relative_tolerance = 1e-3;

struct SceneViewportVertex {
    std::array<float, 3> position{};
    std::array<float, 4> color{1, 1, 1, 1};
};
struct SceneViewportSkinVertex {
    std::array<std::uint16_t, 4> joints{};
    std::array<float, 4> weights{};
    bool operator==(const SceneViewportSkinVertex&) const = default;
};
struct SceneViewportDraw {
    std::uint32_t first_index{0};
    std::uint32_t index_count{0};
    // Column-major projection * view * world; projection already flips Y once.
    std::array<float, 16> transform{};
    std::array<float, 4> base_color{1, 1, 1, 1};
    // Combined model XOR camera reflection; double-sided disables face culling.
    bool mirrored{false};
    bool double_sided{false};
    std::optional<std::uint32_t> palette_index{};
    // A single final, unskinned text draw skips depth testing and writes.
    bool hud{};
};
struct SceneViewportRequest {
    WindowExtent extent{};
    // Each distinct prepared primitive is packed once. Indices address this
    // shared vertex array directly; instances reuse index ranges.
    std::vector<SceneViewportVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<SceneViewportDraw> draws;
    ShaderArtifact vertex_shader;
    ShaderArtifact pixel_shader;
    SceneRevision scene_revision;
    RenderOrigin origin;
    std::optional<ShaderArtifact> skinned_vertex_shader{};
    // When present, one row per uploaded vertex. Rigid rows carry zero weights.
    std::vector<SceneViewportSkinVertex> skin_vertices{};
    // One float matrix per joint slot, in column-major asset space.
    std::vector<std::vector<std::array<float, 16>>> skin_palettes{};
};

// Borrow a complete, asset-bound CPU pose on the caller's serialized thread.
// Placement is in the scene's local frame before applying its render origin.
struct SceneViewportCharacter {
    const CharacterAnimator* animator{};
    math::Mat4 actor_to_scene{1.0};
    const CharacterAppearance* appearance{};
    // Geometry only. Pose and attachment evaluation stay on the source rig.
    const CharacterLodMesh* reduced_mesh{};
};

// CPU-only preparation. Finite representable float MVPs, complete draw/work
// budgets and the exact precompiled scene-unlit shader interface are required.
[[nodiscard]] Result<SceneViewportRequest>
make_scene_viewport_request(const RenderScene& scene, const ShaderArtifact& vertex_shader,
                            const ShaderArtifact& pixel_shader);
[[nodiscard]] Result<SceneViewportRequest>
make_scene_viewport_request(const RenderScene& scene, const ShaderArtifact& vertex_shader,
                            const ShaderArtifact& pixel_shader,
                            std::span<const SceneViewportCharacter> characters,
                            const ShaderArtifact& skinned_vertex_shader);
// Pack the play display in framebuffer pixels after the scene, within the
// same upload and draw budgets. Empty HUDs preserve the static path.
[[nodiscard]] Result<SceneViewportRequest>
make_play_viewport_request(const RenderScene& scene, const ShaderArtifact& vertex_shader,
                           const ShaderArtifact& pixel_shader, const PlayHud& hud);
// Mutable public requests are revalidated at the device boundary. Empty scenes
// clear/read back the viewport; nonempty geometry requires complete draws.
[[nodiscard]] Result<void> validate_scene_viewport_request(const SceneViewportRequest& request);

struct SceneViewportStats {
    WindowExtent extent{};
    std::uint64_t generation{0};
    std::uint64_t retired_generations{0};
    std::uint64_t rendered_frames{0};
    std::uint32_t live_target_resources{0};
    bool pending{false};
    // Idle offscreen storage. Released on incompatible layout, resize, drain or close.
    std::uint32_t reusable_resources{};
};
struct SceneViewportReadback {
    // Linear RGBA8 + D32. Resource counts here describe transient frame handles;
    // the five persistent viewport target handles are reported separately.
    OffscreenReadback pixels;
    SceneViewportStats viewport;
    SceneRevision scene_revision;
    RenderOrigin origin;
    std::uint32_t draw_count{0};
};

} // namespace shark::client
