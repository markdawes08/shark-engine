#include "shark/audio_clip.hpp"

#include "prepared_codec.hpp"

namespace shark {
namespace {
using namespace prepared_detail;
constexpr std::string_view magic = "SHARKPCM";
constexpr std::size_t fields = 5 * sizeof(std::uint32_t);
constexpr std::size_t max_bytes =
    envelope_bytes + fields + audio_clip_maximum_samples * sizeof(float);

void validate_layout(std::uint32_t rate, std::uint32_t channels, std::size_t samples,
                     std::optional<AudioLoop> loop) {
    require(rate >= audio_clip_minimum_rate && rate <= audio_clip_maximum_rate,
            "Audio sample rate must be 8000 through 48000 Hz");
    require(channels == 1 || channels == 2, "Expected mono or stereo PCM");
    require(samples > 0 && samples <= audio_clip_maximum_samples && samples % channels == 0,
            "Invalid audio frame count");
    if (loop)
        require(loop->begin_frame < loop->end_frame && loop->end_frame <= samples / channels,
                "Audio loop must be a nonempty interval within the clip");
}

void validate_sample(float value) {
    require(value >= -1.0F && value <= 1.0F, "Invalid normalized PCM sample");
}
} // namespace

Result<std::vector<std::byte>> prepare_audio_clip(const AudioClip& clip) {
    return boundary<std::vector<std::byte>>("audio.prepare", [&] {
        validate_layout(clip.sample_rate, clip.channels, clip.samples.size(), clip.loop);
        Writer writer{max_bytes - envelope_bytes};
        writer.output.reserve(fields + clip.samples.size() * sizeof(float));
        writer.u32(clip.sample_rate);
        writer.u32(clip.channels);
        writer.u32(static_cast<std::uint32_t>(clip.samples.size() / clip.channels));
        writer.u32(clip.loop ? clip.loop->begin_frame : 0);
        writer.u32(clip.loop ? clip.loop->end_frame : 0);
        for (const auto value : clip.samples) {
            validate_sample(value);
            writer.f32(value);
        }
        return wrap(magic, writer.output, max_bytes, audio_clip_version);
    });
}

Result<AudioClip> load_audio_clip(std::span<const std::byte> payload) {
    return boundary<AudioClip>("audio.load", [&] {
        Reader reader{unwrap(payload, magic, max_bytes, audio_clip_version),
                      audio_clip_maximum_samples * sizeof(float)};
        AudioClip clip{reader.u32(), reader.u32(), {}};
        const auto frames = reader.u32();
        const AudioLoop loop{reader.u32(), reader.u32()};
        if (loop.begin_frame != 0 || loop.end_frame != 0)
            clip.loop = loop;
        // Derive the allocation from the bounded envelope before trusting any counts.
        const auto count = reader.remaining() / sizeof(float);
        validate_layout(clip.sample_rate, clip.channels, count, clip.loop);
        require(frames == count / clip.channels && reader.remaining() % sizeof(float) == 0,
                "Audio payload length differs from its frame count");
        reader.charge(count, sizeof(float));
        clip.samples.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            const auto value = reader.f32();
            validate_sample(value);
            clip.samples.push_back(value);
        }
        reader.finish();
        return clip;
    });
}
} // namespace shark
