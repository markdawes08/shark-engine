#pragma once

#include "shark/error.hpp"

#include <memory>
#include <span>
#include <string>

namespace shark::client::detail {
class AudioConsumer {
  public:
    virtual ~AudioConsumer() = default;
    virtual void render(std::span<float> stereo) noexcept = 0;
};

// One serialized consumer. Failed starts and stop must join it before returning.
class AudioOutputBackend {
  public:
    virtual ~AudioOutputBackend() = default;
    virtual Result<std::string> start(AudioConsumer& consumer) = 0;
    virtual Result<bool> current() = 0;
    virtual void stop() noexcept = 0;
};

std::unique_ptr<AudioOutputBackend> make_audio_output_backend();
} // namespace shark::client::detail
