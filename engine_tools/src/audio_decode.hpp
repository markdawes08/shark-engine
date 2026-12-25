#pragma once

#include <shark/audio_clip.hpp>

#include <stop_token>

namespace shark::tools::detail {

// Only captured source bytes are visible to the offline codecs. Loop points
// belong to import settings and are validated against the decoded frame count.
[[nodiscard]] Result<AudioClip> decode_audio(std::span<const std::byte> source,
                                             std::stop_token stop);

} // namespace shark::tools::detail
