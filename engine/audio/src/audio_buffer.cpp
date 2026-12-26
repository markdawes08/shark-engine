#include "audio_buffer.hpp"

#include <miniaudio.h>

#include <algorithm>
#include <utility>

namespace shark::client {
AudioSound::AudioSound(AudioClip data) : clip_(std::move(data)) {}

Result<std::shared_ptr<const AudioSound>> AudioSound::load(std::span<const std::byte> prepared) {
    auto decoded = load_audio_clip(prepared);
    if (!decoded)
        return std::move(decoded).error();
    try {
        return std::shared_ptr<const AudioSound>{new AudioSound{std::move(decoded).value()}};
    } catch (...) {
        return Error{
            ErrorCode::execution_failed, "Cannot allocate audio sound", {"audio.sound.load"}};
    }
}

namespace detail {
struct AudioBuffer::Impl {
    std::shared_ptr<const AudioSound> sound;
    ma_audio_buffer buffer{};
    bool initialized{};
    bool repeat{};
    std::uint32_t position{};

    explicit Impl(std::shared_ptr<const AudioSound> data, bool looping)
        : sound(std::move(data)), repeat(looping) {}

    bool copy(std::uint32_t start, std::size_t count, float* output) noexcept {
        return ma_audio_buffer_seek_to_pcm_frame(&buffer, start) == MA_SUCCESS &&
               ma_audio_buffer_read_pcm_frames(&buffer, output, count, MA_FALSE) == count;
    }
    ~Impl() {
        if (initialized)
            ma_audio_buffer_uninit(&buffer);
    }
};

AudioBuffer::AudioBuffer(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
AudioBuffer::~AudioBuffer() = default;

Result<std::unique_ptr<AudioBuffer>> AudioBuffer::open(std::span<const std::byte> prepared,
                                                       bool repeat) {
    auto sound = AudioSound::load(prepared);
    if (!sound)
        return std::move(sound).error();
    return bind(std::move(sound).value(), repeat);
}

Result<std::unique_ptr<AudioBuffer>> AudioBuffer::bind(std::shared_ptr<const AudioSound> sound,
                                                       bool repeat) {
    if (!sound)
        return Error{ErrorCode::invalid_argument, "Missing audio sound", {"audio.buffer.open"}};
    try {
        auto impl = std::make_unique<Impl>(std::move(sound), repeat);
        const auto& clip = impl->sound->clip();
        auto config = ma_audio_buffer_config_init(ma_format_f32, clip.channels,
                                                  clip.samples.size() / clip.channels,
                                                  clip.samples.data(), nullptr);
        config.sampleRate = clip.sample_rate;
        auto& buffer = impl->buffer;
        impl->initialized = ma_audio_buffer_init(&config, &buffer) == MA_SUCCESS;
        if (!impl->initialized)
            return Error{
                ErrorCode::execution_failed, "Cannot bind audio PCM", {"audio.buffer.open"}};
        return std::unique_ptr<AudioBuffer>{new AudioBuffer{std::move(impl)}};
    } catch (...) {
        return Error{
            ErrorCode::execution_failed, "Cannot allocate audio buffer", {"audio.buffer.open"}};
    }
}

const AudioClip& AudioBuffer::clip() const& noexcept {
    return impl_->sound->clip();
}

Result<std::size_t> AudioBuffer::read(std::span<float> output) {
    if (output.size() % clip().channels != 0)
        return Error{
            ErrorCode::invalid_argument, "Expected whole PCM frames", {"audio.buffer.read"}};
    if (output.empty())
        return std::size_t{0};
    std::size_t frames{};
    if (!read_at(impl_->position, impl_->repeat, output, frames))
        return Error{ErrorCode::execution_failed, "Cannot read audio PCM", {"audio.buffer.read"}};
    return frames;
}

bool AudioBuffer::read_at(std::uint32_t frame, bool looping, std::span<float> output,
                          std::size_t& frames) noexcept {
    const auto& data = clip();
    const auto total = static_cast<std::uint32_t>(data.samples.size() / data.channels);
    const auto loop = looping && data.loop ? *data.loop : AudioLoop{0, total};
    if (frame > loop.end_frame || output.size() % data.channels != 0)
        return false;
    const auto requested = output.size() / data.channels;
    frames = std::min<std::size_t>(requested, loop.end_frame - frame);
    if (frames && !impl_->copy(frame, frames, output.data()))
        return false;
    impl_->position = frame + static_cast<std::uint32_t>(frames);
    if (!looping || frames == requested)
        return true;

    // Repeated custom boundaries can trip the generic data-source empty-loop
    // guard. Read one period from miniaudio, then double the initialized prefix
    // with disjoint copies. Even a one-frame loop needs at most two native reads.
    const auto length = loop.end_frame - loop.begin_frame;
    const auto remaining = requested - frames;
    auto* repeats = output.data() + frames * data.channels;
    auto filled = std::min<std::size_t>(length, remaining);
    if (!impl_->copy(loop.begin_frame, filled, repeats))
        return false;
    while (filled < remaining) {
        const auto count = std::min(filled, remaining - filled);
        ma_copy_pcm_frames(repeats + filled * data.channels, repeats, count, ma_format_f32,
                           data.channels);
        filled += count;
    }
    impl_->position = loop.begin_frame + static_cast<std::uint32_t>(remaining % length);
    frames = requested;
    return true;
}
} // namespace detail
} // namespace shark::client
