#include "audio_decode.hpp"

#include "prepared_codec.hpp"
#include <shark/tools/asset_import.hpp>

#include <dr_wav.h>
#include <ogg/ogg.h>
#define OV_EXCLUDE_STATIC_CALLBACKS
#include <vorbis/vorbisfile.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>

namespace shark::tools::detail {
namespace {
using namespace shark::prepared_detail;

void poll(const std::stop_token& stop) {
    if (stop.stop_requested())
        fail("Audio import cancelled", ErrorCode::execution_failed);
}

void check_format(std::uint32_t rate, std::uint32_t channels) {
    require(rate >= audio_clip_minimum_rate && rate <= audio_clip_maximum_rate &&
                (channels == 1 || channels == 2),
            "Expected mono or stereo audio at 8000 to 48000 Hz");
}

// Check every chunk before dr_wav sees it. Its general-purpose reader can
// otherwise accept partial frames and shorten truncated data to fit the file.
AudioClip decode_wave(Bytes source, const std::stop_token& stop) {
    require(source.size() >= 12 && std::memcmp(source.data() + 8, "WAVE", 4) == 0,
            "Expected a RIFF/WAVE header");
    const auto* input = reinterpret_cast<const drwav_uint8*>(source.data());
    require(drwav_bytes_to_u32(input + 4) == source.size() - 8, "Invalid WAV file length");
    AudioClip clip{};
    std::uint32_t stride{};
    std::size_t frames{};
    std::optional<std::uint32_t> fact;
    std::size_t chunks{};
    for (std::size_t offset = 12; offset < source.size();) {
        poll(stop);
        require(++chunks <= 256 && source.size() - offset >= 8, "Invalid WAV chunk table");
        const auto* chunk = input + offset;
        const auto* data = chunk + 8;
        const std::size_t size = drwav_bytes_to_u32(chunk + 4);
        const auto padded = size + (size & 1U);
        require(padded <= source.size() - offset - 8, "Truncated WAV chunk");
        offset += 8 + padded;
        if (std::memcmp(chunk, "fmt ", 4) == 0) {
            require(!stride && (size == 16 || (size == 18 && drwav_bytes_to_u16(data + 16) == 0)),
                    "Invalid or repeated WAV format");
            const auto format = drwav_bytes_to_u16(data);
            const auto bits = drwav_bytes_to_u16(data + 14);
            require((format == DR_WAVE_FORMAT_PCM &&
                     (bits == 8 || bits == 16 || bits == 24 || bits == 32)) ||
                        (format == DR_WAVE_FORMAT_IEEE_FLOAT && bits == 32),
                    "Expected 8/16/24/32-bit integer or 32-bit float WAV");
            clip.channels = drwav_bytes_to_u16(data + 2);
            clip.sample_rate = drwav_bytes_to_u32(data + 4);
            check_format(clip.sample_rate, clip.channels);
            stride = clip.channels * bits / 8U;
            require(drwav_bytes_to_u16(data + 12) == stride &&
                        drwav_bytes_to_u32(data + 8) == clip.sample_rate * stride,
                    "Invalid WAV block alignment or byte rate");
        } else if (std::memcmp(chunk, "fact", 4) == 0) {
            require(!fact && size == 4, "Invalid WAV fact chunk");
            fact = drwav_bytes_to_u32(data);
        } else if (std::memcmp(chunk, "data", 4) == 0) {
            require(stride && !frames && size && size % stride == 0,
                    "Expected one nonempty WAV data chunk of complete frames after fmt");
            frames = size / stride;
        }
    }
    require(frames && (!fact || *fact == frames) &&
                frames <= audio_clip_maximum_samples / clip.channels,
            "Invalid WAV frame count");

    drwav wav{};
    require(drwav_init_memory_ex(&wav, source.data(), source.size(), nullptr, nullptr,
                                 DRWAV_SEQUENTIAL, nullptr) != 0,
            "WAV decoder rejected the source");
    struct Close {
        drwav& wav;
        ~Close() {
            drwav_uninit(&wav);
        }
    } close{wav};
    require(wav.channels == clip.channels && wav.sampleRate == clip.sample_rate &&
                wav.totalPCMFrameCount == frames,
            "WAV decoder disagrees with the file layout");
    clip.samples.resize(frames * clip.channels);
    for (std::size_t i = 0; i < frames;) {
        poll(stop);
        const auto count = std::min<std::size_t>(frames - i, 4096);
        auto* output = clip.samples.data() + i * clip.channels;
        require(drwav_read_pcm_frames_f32(&wav, count, output) == count, "Incomplete WAV data");
        for (std::size_t j = 0; j < count * clip.channels; ++j)
            require(output[j] >= -1.F && output[j] <= 1.F, "WAV sample outside [-1, 1]");
        i += count;
    }
    return clip;
}

// A short setup packet can declare much larger codebooks than its own
// length. Limit both the per-book sort scratch and total expanded vectors
// before libvorbis builds them. Xiph still validates and decodes the books.
void check_codebooks(const ogg_packet& packet) {
    oggpack_buffer bits{};
    oggpack_readinit(&bits, packet.packet, static_cast<int>(packet.bytes));
    const auto read = [&](int width) {
        const auto value = oggpack_read(&bits, width);
        require(value >= 0, "Truncated Vorbis codebooks");
        return static_cast<unsigned>(value);
    };
    oggpack_adv(&bits, 56); // packet type and Vorbis signature
    const unsigned books = read(8) + 1U;
    unsigned budget = 262144;
    for (unsigned i = 0; i < books; ++i) {
        require(read(24) == 0x564342U, "Invalid Vorbis codebook marker");
        const auto dimensions = read(16);
        const auto entries = read(24);
        require(dimensions && dimensions <= 16 && entries && entries <= 8192 &&
                    entries * dimensions <= budget,
                "Vorbis codebook exceeds its budget");
        budget -= entries * dimensions;
        if (read(1)) {
            auto length = read(5) + 1U;
            for (auto left = entries; left != 0;) {
                const auto run = read(static_cast<int>(std::bit_width(left)));
                require(length++ <= 32 && run <= left, "Invalid ordered Vorbis codebook");
                left -= run;
            }
        } else {
            const auto sparse = read(1);
            for (unsigned j = 0; j < entries; ++j)
                if (!sparse || read(1))
                    read(5);
        }
        const auto lookup = read(4);
        require(lookup <= 2, "Invalid Vorbis lookup type");
        if (!lookup)
            continue;
        oggpack_adv(&bits, 64); // minimum and delta
        const auto width = read(4) + 1U;
        read(1); // sequence flag
        unsigned values = entries * dimensions;
        if (lookup == 1) {
            // Integer nth root per the implicit lookup table format.
            values = 1;
            while (true) {
                unsigned product = 1;
                for (unsigned n = 0; n < dimensions && product <= entries; ++n)
                    product *= values + 1U;
                if (product > entries)
                    break;
                ++values;
            }
        }
        oggpack_adv(&bits, static_cast<int>(values * width));
    }
    require(bits.ptr, "Truncated Vorbis lookup table");
}

// Vorbisfile recovers from holes and seeks past unrelated streams. Require
// exactly one complete stream before accepting any of its recovered PCM.
std::size_t check_ogg(Bytes source, const std::stop_token& stop) {
    struct Headers {
        ogg_sync_state sync{};
        ogg_stream_state stream{};
        vorbis_info info{};
        vorbis_comment comments{};
        ~Headers() {
            vorbis_comment_clear(&comments);
            vorbis_info_clear(&info);
            ogg_stream_clear(&stream);
            ogg_sync_clear(&sync);
        }
    } state;
    vorbis_info_init(&state.info);
    vorbis_comment_init(&state.comments);
    ogg_sync_init(&state.sync);
    const auto length = static_cast<long>(source.size());
    auto* buffer = ogg_sync_buffer(&state.sync, length);
    if (!buffer)
        fail("Ogg page allocation failed", ErrorCode::execution_failed);
    std::memcpy(buffer, source.data(), source.size());
    require(ogg_sync_wrote(&state.sync, length) == 0, "Ogg page buffering failed");

    bool continued = false;
    int serial{};
    long pages{};
    unsigned packets{};
    std::size_t frames{}, previous_block{};
    std::size_t remaining = source.size();
    while (remaining) {
        poll(stop);
        ogg_page page{};
        const auto size = ogg_sync_pageseek(&state.sync, &page);
        require(size > 0 && ++pages <= 4096, "Invalid Ogg page, checksum or page budget");
        remaining -= static_cast<std::size_t>(size);
        const bool first = pages == 1;
        const bool last = remaining == 0;
        require(ogg_page_version(&page) == 0 && (page.header[5] & 0xf8U) == 0 &&
                    page.header[26] != 0 && ogg_page_pageno(&page) == pages - 1 &&
                    (ogg_page_bos(&page) != 0) == first && (ogg_page_eos(&page) != 0) == last &&
                    (ogg_page_continued(&page) != 0) == continued,
                "Expected consecutive pages of one complete Ogg stream");
        continued = page.header[page.header_len - 1] == 255;
        if (first) {
            serial = ogg_page_serialno(&page);
            require(page.body_len == 30 && ogg_page_packets(&page) == 1 &&
                        ogg_stream_init(&state.stream, serial) == 0,
                    "Invalid Ogg Vorbis identification page");
        }
        require(ogg_page_serialno(&page) == serial && ogg_stream_pagein(&state.stream, &page) == 0,
                "Invalid or multiplexed Ogg stream");
        const auto before = packets;
        ogg_packet packet{};
        while (const auto result = ogg_stream_packetout(&state.stream, &packet)) {
            require(result > 0 && packet.bytes > 0 && packet.bytes <= 65536 && ++packets <= 16384,
                    "Invalid Ogg packet or packet budget");
            if (packets <= 3) {
                require(packet.bytes >= 7 && packet.packet[0] == packets * 2U - 1U &&
                            std::memcmp(packet.packet + 1, "vorbis", 6) == 0,
                        "Missing Vorbis header");
                if (packets == 3)
                    check_codebooks(packet);
                require(vorbis_synthesis_headerin(&state.info, &state.comments, &packet) == 0,
                        "Invalid Vorbis header");
                if (packets == 1)
                    check_format(static_cast<std::uint32_t>(state.info.rate),
                                 static_cast<std::uint32_t>(state.info.channels));
            } else {
                require(before >= 3, "Expected Vorbis audio on a fresh page");
                const auto size_in_frames = vorbis_packet_blocksize(&state.info, &packet);
                require(size_in_frames > 0, "Invalid Vorbis audio packet mode");
                const auto block = static_cast<std::size_t>(size_in_frames);
                if (previous_block)
                    frames += (previous_block + block) / 4;
                previous_block = block;
                require(frames <= audio_clip_maximum_samples + 4096,
                        "Vorbis decode budget exceeded");
            }
        }
        const auto granule = ogg_page_granulepos(&page);
        if (last) {
            require(!continued && packets > 3 && packets > before && granule > 0 &&
                        static_cast<std::size_t>(granule) <= frames &&
                        static_cast<std::size_t>(granule) <=
                            audio_clip_maximum_samples /
                                static_cast<std::size_t>(state.info.channels),
                    "Invalid final Vorbis frame count");
            return static_cast<std::size_t>(granule);
        }
        require(granule == (packets == before ? -1 : static_cast<ogg_int64_t>(frames)),
                "Vorbis page position differs from decoded blocks");
    }
    fail("Missing final Ogg page");
}

std::size_t read_source(void* output, std::size_t width, std::size_t count, void* data) noexcept {
    auto& input = *static_cast<Bytes*>(data);
    const auto items = width ? std::min(input.size() / width, count) : 0;
    if (items) {
        std::memcpy(output, input.data(), items * width);
        input = input.subspan(items * width);
    }
    return items;
}

AudioClip decode_vorbis(Bytes source, const std::stop_token& stop) {
    const auto frames = check_ogg(source, stop);
    poll(stop);
    OggVorbis_File file{};
    constexpr ov_callbacks callbacks{read_source, nullptr, nullptr, nullptr};
    // The checked identification page is exactly 27 + 1 + 30 bytes.
    // Supply it up front so libogg's first page search has backing storage.
    constexpr long header_size = 58;
    const auto* header = reinterpret_cast<const char*>(source.data());
    source = source.subspan(header_size);
    require(ov_open_callbacks(&source, &file, header, header_size, callbacks) == 0,
            "Vorbis decoder rejected the source");
    struct Close {
        OggVorbis_File& file;
        ~Close() {
            ov_clear(&file);
        }
    } close{file};
    const auto* info = ov_info(&file, -1);
    require(info != nullptr, "Missing Vorbis stream format");
    AudioClip clip{
        static_cast<std::uint32_t>(info->rate), static_cast<std::uint32_t>(info->channels), {}};
    check_format(clip.sample_rate, clip.channels);
    require(frames <= audio_clip_maximum_samples / clip.channels, "Too many Vorbis samples");
    clip.samples.reserve(frames * clip.channels);
    std::size_t decoded{};
    while (true) {
        poll(stop);
        float** pcm{};
        int stream{};
        const auto result = ov_read_float(&file, &pcm, 4096, &stream);
        if (!result)
            break;
        require(result > 0 && pcm && stream == 0 &&
                    static_cast<std::size_t>(result) <= frames - decoded,
                "Invalid Vorbis audio or excess frames");
        decoded += static_cast<std::size_t>(result);
        for (long i = 0; i < result; ++i)
            for (std::uint32_t channel = 0; channel < clip.channels; ++channel) {
                const auto sample = pcm[channel][i];
                require(std::isfinite(sample), "Nonfinite Vorbis sample");
                // Lossy reconstruction can overshoot full scale.
                clip.samples.push_back(std::clamp(sample, -1.F, 1.F));
            }
    }
    require(decoded == frames && source.empty(), "Incomplete Vorbis decode");
    return clip;
}
} // namespace

Result<AudioClip> decode_audio(std::span<const std::byte> source, std::stop_token stop) {
    return prepared_detail::boundary<AudioClip>("asset.audio.decode", [&] {
        poll(stop);
        prepared_detail::require(source.size() >= 4 &&
                                     source.size() <= asset_import_maximum_source_bytes,
                                 "Invalid audio source length");
        if (std::memcmp(source.data(), "RIFF", 4) == 0)
            return decode_wave(source, stop);
        if (std::memcmp(source.data(), "OggS", 4) == 0)
            return decode_vorbis(source, stop);
        prepared_detail::fail("Expected a WAV or Ogg Vorbis source");
    });
}
} // namespace shark::tools::detail
