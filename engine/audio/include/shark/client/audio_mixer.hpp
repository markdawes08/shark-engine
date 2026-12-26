#pragma once

#include "shark/audio_clip.hpp"

#include <memory>

namespace shark::client {

inline constexpr std::uint32_t audio_mixer_sample_rate = 48000;
inline constexpr std::size_t audio_mixer_channels = 2;
inline constexpr std::size_t audio_mixer_maximum_frames = 2048;
inline constexpr std::size_t audio_mixer_maximum_voices = 32;
inline constexpr std::size_t audio_mixer_maximum_commands = 128;

// Only checked prepared bytes can create a sound. Voices share its immutable PCM.
class AudioSound final {
  public:
    [[nodiscard]] static Result<std::shared_ptr<const AudioSound>>
    load(std::span<const std::byte> prepared);
    AudioSound(const AudioSound&) = delete;
    AudioSound& operator=(const AudioSound&) = delete;
    [[nodiscard]] const AudioClip& clip() const& noexcept {
        return clip_;
    }

  private:
    explicit AudioSound(AudioClip data);
    AudioClip clip_;
};

struct AudioVoiceHandle {
    std::uint64_t mixer{};
    std::uint32_t slot{};
    std::uint64_t generation{};
    bool operator==(const AudioVoiceHandle&) const = default;
};

struct AudioPlayback {
    float volume{1.F}; // Linear gain in [0, 1].
    bool looping{};
};

enum class AudioVoiceState { queued, playing, paused, stopped, finished, faulted };
struct AudioVoiceStatus {
    AudioVoiceState state{};
    std::uint32_t source_frame{}; // Floor of the next source position.
    float volume{};
    bool looping{};
    bool stop_requested{};
};

enum class AudioRenderStatus { ok, invalid_block, busy, closed, voice_fault };

// The creating thread owns commands, observations, collection and destruction.
// Only render can run concurrently. Disconnect and join consumers before destruction.
class AudioMixer final {
  public:
    [[nodiscard]] static Result<std::unique_ptr<AudioMixer>> create();
    ~AudioMixer();
    AudioMixer(const AudioMixer&) = delete;
    AudioMixer& operator=(const AudioMixer&) = delete;

    // Admission reserves a slot. The next render snapshot applies commands in order.
    [[nodiscard]] Result<AudioVoiceHandle> play(std::shared_ptr<const AudioSound> sound,
                                                AudioPlayback playback = {});
    [[nodiscard]] Result<void> pause(AudioVoiceHandle voice);
    [[nodiscard]] Result<void> resume(AudioVoiceHandle voice);
    [[nodiscard]] Result<void> set_volume(AudioVoiceHandle voice, float volume);
    [[nodiscard]] Result<void> set_looping(AudioVoiceHandle voice, bool looping);
    [[nodiscard]] Result<void> stop(AudioVoiceHandle voice);
    [[nodiscard]] Result<void> stop_all();

    // Last applied state plus the owner's stop request. A terminal handle remains
    // observable until collection, slot reuse or close.
    [[nodiscard]] Result<AudioVoiceStatus> status(AudioVoiceHandle voice) const;
    [[nodiscard]] Result<std::size_t> collect();
    [[nodiscard]] Result<void> close();

    // Single consumer. Replace 1..2048 interleaved stereo frames without blocking.
    // Invalid spans are untouched. Closed or contested renders return silence.
    [[nodiscard]] AudioRenderStatus render(std::span<float> output) noexcept;

  private:
    friend class SceneAudio;
    [[nodiscard]] Result<void> check_owner() const;
    [[nodiscard]] Result<void> sync_sources(std::span<struct SceneAudioSource> sources,
                                            std::span<const struct SceneAudioClip> clips);
    struct Impl;
    explicit AudioMixer(std::uint64_t id);
    std::unique_ptr<Impl> impl_;
};
} // namespace shark::client
