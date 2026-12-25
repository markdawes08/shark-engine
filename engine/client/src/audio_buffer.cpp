#include "audio_buffer.hpp"

#include <miniaudio.h>

#include <utility>

namespace shark::client::detail {
struct AudioBuffer::Impl {
    AudioClip clip;
    ma_audio_buffer buffer{};
    bool initialized{};

    explicit Impl(AudioClip data) : clip(std::move(data)) {}
    ~Impl() {
        if (initialized)
            ma_audio_buffer_uninit(&buffer);
    }
};

AudioBuffer::AudioBuffer(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
AudioBuffer::~AudioBuffer() = default;

Result<std::unique_ptr<AudioBuffer>> AudioBuffer::open(std::span<const std::byte> prepared,
                                                       bool repeat) {
    auto decoded = load_audio_clip(prepared);
    if (!decoded)
        return std::move(decoded).error();
    try {
        auto impl = std::make_unique<Impl>(std::move(decoded).value());
        const auto& clip = impl->clip;
        auto config = ma_audio_buffer_config_init(ma_format_f32, clip.channels,
                                                  clip.samples.size() / clip.channels,
                                                  clip.samples.data(), nullptr);
        config.sampleRate = clip.sample_rate;
        auto& buffer = impl->buffer;
        impl->initialized = ma_audio_buffer_init(&config, &buffer) == MA_SUCCESS;
        if (!impl->initialized ||
            (repeat && clip.loop &&
             ma_data_source_set_loop_point_in_pcm_frames(&buffer, clip.loop->begin_frame,
                                                         clip.loop->end_frame) != MA_SUCCESS) ||
            (repeat && ma_data_source_set_looping(&buffer, MA_TRUE) != MA_SUCCESS))
            return Error{
                ErrorCode::execution_failed, "Cannot bind audio PCM", {"audio.buffer.open"}};
        return std::unique_ptr<AudioBuffer>{new AudioBuffer{std::move(impl)}};
    } catch (...) {
        return Error{
            ErrorCode::execution_failed, "Cannot allocate audio buffer", {"audio.buffer.open"}};
    }
}

const AudioClip& AudioBuffer::clip() const& noexcept {
    return impl_->clip;
}

Result<std::size_t> AudioBuffer::read(std::span<float> output) {
    if (output.size() % impl_->clip.channels != 0)
        return Error{
            ErrorCode::invalid_argument, "Expected whole PCM frames", {"audio.buffer.read"}};
    if (output.empty())
        return std::size_t{0};
    ma_uint64 frames = 0;
    const auto status = ma_data_source_read_pcm_frames(
        &impl_->buffer, output.data(), output.size() / impl_->clip.channels, &frames);
    if (status != MA_SUCCESS && status != MA_AT_END)
        return Error{ErrorCode::execution_failed, "Cannot read audio PCM", {"audio.buffer.read"}};
    return static_cast<std::size_t>(frames);
}
} // namespace shark::client::detail
