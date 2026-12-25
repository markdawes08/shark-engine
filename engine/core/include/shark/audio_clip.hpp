#pragma once

#include "shark/error.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace shark {

// Interleaved, finite, normalized PCM. A stereo frame contains left then right.
// Loops count source frames, with the end just past the last repeated frame.
inline constexpr std::uint32_t audio_clip_version = 1;
inline constexpr std::uint32_t audio_clip_minimum_rate = 8000;
inline constexpr std::uint32_t audio_clip_maximum_rate = 48000;
inline constexpr std::size_t audio_clip_maximum_samples = 480000;

struct AudioLoop {
    std::uint32_t begin_frame;
    std::uint32_t end_frame;
    bool operator==(const AudioLoop&) const = default;
};

struct AudioClip {
    std::uint32_t sample_rate;
    std::uint32_t channels;
    std::vector<float> samples;
    std::optional<AudioLoop> loop{};
    bool operator==(const AudioClip&) const = default;
};

// Exact-version development data. Source format decoding belongs to EngineTools.
[[nodiscard]] Result<std::vector<std::byte>> prepare_audio_clip(const AudioClip& clip);
[[nodiscard]] Result<AudioClip> load_audio_clip(std::span<const std::byte> payload);

} // namespace shark
