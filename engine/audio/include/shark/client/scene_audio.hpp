#pragma once

#include "shark/client/audio_mixer.hpp"
#include "shark/play_audio.hpp"
#include "shark/scene_render.hpp"

namespace shark::client {

// Borrowed only for update. Active voices retain their own immutable sound.
struct SceneAudioClip {
    AssetId id;
    std::shared_ptr<const AudioSound> sound;
};

struct SceneAudioSource {
    EntityHandle entity;
    AssetId clip;
    float gain;
    bool looping;
    bool play_on_start;
    std::optional<AudioVoiceHandle> voice{};
    // A stopping voice may still occupy a mixer slot. Render and update again.
    bool pending_start{};
    // Overrides last for this attachment only. Authored settings stay unchanged.
    std::optional<double> volume_override{};
    std::optional<bool> loop_override{};
    bool paused{};
    bool restart{};
};

struct SceneAudioFrame {
    SceneRevision revision;
    RenderOrigin origin;
    std::optional<EntityHandle> listener{};
    std::vector<SceneAudioSource> sources{};
};

// One client presentation owner per live Scene incarnation. No Scene is retained.
// Only render may run concurrently. Join the consumer before destruction.
class SceneAudio final {
  public:
    [[nodiscard]] static Result<std::unique_ptr<SceneAudio>> create();
    SceneAudio(const SceneAudio&) = delete;
    SceneAudio& operator=(const SceneAudio&) = delete;

    // Supply one exact binding per referenced enabled clip. The same asset may
    // serve many sources. Explicit starts are for idle sources without autoplay.
    [[nodiscard]] Result<void> update(const Scene& scene, SceneRevision expected,
                                      std::span<const SceneAudioClip> clips,
                                      const RenderOrigin& origin = {},
                                      std::span<const EntityHandle> starts = {});
    // Owner-thread view of the last admitted frame, invalidated by update or close.
    [[nodiscard]] const SceneAudioFrame& frame() const& noexcept {
        return frame_;
    }
    [[nodiscard]] Result<AudioVoiceStatus> status(AudioVoiceHandle handle) const;
    [[nodiscard]] AudioRenderStatus render(std::span<float> output) noexcept;
    [[nodiscard]] Result<void> close();

  private:
    friend class OfflineAudio;
    Result<void> submit(const Scene&, SceneRevision, std::span<const SceneAudioClip>,
                        const RenderOrigin&, std::span<const EntityHandle>,
                        std::span<const PlayAudioCommand>);
    explicit SceneAudio(std::unique_ptr<AudioMixer> mixer);
    std::unique_ptr<AudioMixer> mixer_;
    SceneAudioFrame frame_{};
};
} // namespace shark::client
