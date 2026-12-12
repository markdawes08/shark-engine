#pragma once

#include "shark/character_asset.hpp"

#include <memory>

namespace shark {

enum class CharacterPlaybackMode { clamp, loop };

struct CharacterPlayback {
    std::uint32_t clip{};
    double seconds{};
    CharacterPlaybackMode mode{CharacterPlaybackMode::clamp};
    bool operator==(const CharacterPlayback&) const = default;
};

// Dense node and skin indices refer to the animation's retained asset.
struct CharacterPose {
    std::vector<Transform> locals;
    std::vector<math::Mat4> node_to_asset;
    // In palette order: joint-to-asset matrix times the corresponding inverse bind.
    std::vector<std::vector<math::Mat4>> skin_palettes;
    bool operator==(const CharacterPose&) const = default;
};

// Owns a validated snapshot. Const evaluation can be shared by many characters.
class CharacterAnimation final {
  public:
    [[nodiscard]] static Result<std::shared_ptr<const CharacterAnimation>>
    create(const CharacterAsset& asset);
    CharacterAnimation(const CharacterAnimation&) = delete;
    CharacterAnimation& operator=(const CharacterAnimation&) = delete;

    [[nodiscard]] const CharacterAsset& asset() const noexcept;
    [[nodiscard]] const CharacterPose& rest_pose() const noexcept;
    [[nodiscard]] Result<double> clip_duration(std::uint32_t clip) const;
    [[nodiscard]] Result<CharacterPose> sample(CharacterPlayback playback) const;

  private:
    friend class CharacterAnimator;
    CharacterAnimation(const CharacterAsset& asset, CharacterPose rest,
                       std::vector<double> durations);
    [[nodiscard]] Result<CharacterPlayback> resolve(CharacterPlayback playback) const;
    [[nodiscard]] CharacterPlayback step(CharacterPlayback playback, double seconds) const;
    [[nodiscard]] std::vector<Transform> sample_locals(CharacterPlayback resolved) const;

    CharacterAsset asset_;
    CharacterPose rest_;
    std::vector<double> durations_;
};

// One caller owns each animator and supplies elapsed presentation time.
class CharacterAnimator final {
  public:
    [[nodiscard]] static Result<CharacterAnimator>
    create(std::shared_ptr<const CharacterAnimation> animation);
    CharacterAnimator(CharacterAnimator&&) noexcept = default;
    CharacterAnimator& operator=(CharacterAnimator&&) noexcept = default;

    [[nodiscard]] const CharacterAnimation* animation() const noexcept;
    [[nodiscard]] const CharacterPose& pose() const noexcept;
    // During a transition this is the destination's resolved time.
    [[nodiscard]] std::optional<CharacterPlayback> playback() const noexcept;
    [[nodiscard]] bool transitioning() const noexcept;
    // Zero duration cuts to the destination. A positive duration starts from
    // the current clip, or holds the displayed pose if idle or already fading.
    [[nodiscard]] Result<void> play(CharacterPlayback playback, double transition_seconds = 0.0);
    [[nodiscard]] Result<void> advance(double seconds);

  private:
    struct Transition {
        std::optional<CharacterPlayback> source;
        std::vector<Transform> frozen_source;
        double elapsed{};
        double duration{};
    };
    CharacterAnimator(std::shared_ptr<const CharacterAnimation> animation, CharacterPose rest);

    std::shared_ptr<const CharacterAnimation> animation_;
    CharacterPose pose_;
    std::optional<CharacterPlayback> playback_;
    std::optional<Transition> transition_;
};

} // namespace shark
