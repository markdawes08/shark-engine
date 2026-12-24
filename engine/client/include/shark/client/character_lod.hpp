#pragma once

#include "shark/client/character_lod_mesh.hpp"
#include "shark/client/scene_viewport.hpp"

namespace shark::client {

// Only decorative actors may disappear under pressure. Focused actors (the
// local player and current target, for example) always use the current full pose.
enum class CharacterPriority { focused, gameplay, decorative };
enum class CharacterVisibility { visible, outside, subpixel, over_budget };
enum class CharacterQuality { standard, reduced };

struct CharacterLodActor {
    // Nonzero, unique within a view. Assign a fresh value on life/session change.
    std::uint64_t instance;
    std::shared_ptr<const CharacterAnimation> rig;
    math::Mat4 actor_to_scene{1.0};
    std::optional<CharacterPlayback> playback{};
    const CharacterAppearance* appearance{};
    std::shared_ptr<const CharacterLodMesh> mesh{};
    CharacterPriority priority{CharacterPriority::gameplay};
};

struct CharacterLodLimits {
    CharacterQuality quality{CharacterQuality::standard};
    std::size_t visible_actors{32};
    std::size_t upload_bytes{8 * 1024 * 1024};
    std::size_t submitted_indices{1'572'864};
    std::size_t pose_bytes{8 * 1024 * 1024};
};

struct CharacterLodDecision {
    std::uint64_t instance;
    CharacterVisibility visibility{CharacterVisibility::visible};
    double extent_pixels{};
    bool reduced_mesh{};
    double mesh_error_pixels{};
    double mesh_depth_error{};
    bool held_pose{};
    double pose_age_seconds{};
};

struct CharacterLodFrame {
    SceneViewportRequest request;
    // Same order as the supplied actor list. Counts include static draws.
    std::vector<CharacterLodDecision> decisions;
    std::size_t upload_bytes{};
    std::size_t submitted_indices{};
    std::size_t pose_bytes{};
    std::size_t evaluated_poses{};
    std::size_t inspected_indices{};
};

// One serialized owner per view. Supply absolute presentation time and
// absolute clip phase. Failed preparation leaves prior samples intact.
class CharacterLodViewport final {
  public:
    [[nodiscard]] Result<CharacterLodFrame>
    prepare(const RenderScene& scene, const ShaderArtifact& vertex, const ShaderArtifact& pixel,
            const ShaderArtifact& skinned_vertex, std::span<const CharacterLodActor> actors,
            double seconds, CharacterLodLimits limits = {});

  private:
    struct Entry {
        std::uint64_t instance;
        std::shared_ptr<const CharacterAnimator> animator;
        double sampled_at;
        std::optional<CharacterPlayback> requested;
        bool distant;
        bool reduced_mesh;
    };
    std::vector<Entry> previous_;
    double last_time_{};
    std::uint64_t scene_instance_{};
};

} // namespace shark::client
