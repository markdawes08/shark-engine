#pragma once

#include "shark/audio_clip.hpp"

#include <memory>

namespace shark::client::detail {

// A device-free cursor over owned, validated PCM. Construct and release on
// the owner thread. Reads neither access files nor grow the output buffer.
class AudioBuffer final {
  public:
    [[nodiscard]] static Result<std::unique_ptr<AudioBuffer>>
    open(std::span<const std::byte> prepared, bool repeat);
    ~AudioBuffer();
    AudioBuffer(const AudioBuffer&) = delete;
    AudioBuffer& operator=(const AudioBuffer&) = delete;

    [[nodiscard]] const AudioClip& clip() const& noexcept;
    // Returns whole frames. A short read leaves the rest of output untouched.
    [[nodiscard]] Result<std::size_t> read(std::span<float> output);

  private:
    struct Impl;
    explicit AudioBuffer(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace shark::client::detail
