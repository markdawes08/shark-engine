#pragma once

#include "shark/play_audio.hpp"

#include <memory>
#include <optional>
#include <string>

namespace shark {
class MonotonicClock;
}

namespace shark::client {
namespace detail {
class AudioOutputBackend;
struct AudioOutputTestAccess;
} // namespace detail

struct AudioOutputStats {
    bool active{};
    std::string endpoint;
    std::uint64_t generation{}, queued_frames{}, played_frames{}, nonzero_frames{},
        dropped_frames{}, silence_frames{};
};

// Single creating thread, including destruction. Submit copies a complete mixer
// block. Service once per host frame, including during pauses, for lazy startup
// and recovery. A reported outage does not invalidate the simulation.
class AudioOutput final : public PlayAudioOutput {
  public:
    AudioOutput();
    ~AudioOutput() override;
    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;
    void submit(std::span<const float> stereo) noexcept override;
    void reset() noexcept override;
    [[nodiscard]] std::optional<Error> service();
    [[nodiscard]] AudioOutputStats stats() const;

  private:
    friend struct detail::AudioOutputTestAccess;
    AudioOutput(std::unique_ptr<detail::AudioOutputBackend> backend, MonotonicClock* clock);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace shark::client
