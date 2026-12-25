// Original in-memory WAV samples and the licensed noise burst in fixtures/audio.
#include <shark/audio_clip.hpp>
#include <shark/tools/audio_asset.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <span>
#include <stop_token>
#include <string_view>

namespace {
using namespace shark;
using namespace shark::tools;
using Bytes = std::vector<std::byte>;

template <typename T> T take(Result<T> result) {
    if (!result)
        FAIL(result.error().context.operation << " " << result.error().message);
    return std::move(result).value();
}

void store(Bytes& data, std::size_t offset, std::uint32_t value, unsigned width = 4) {
    for (unsigned i = 0; i < width; ++i)
        data.at(offset + i) = static_cast<std::byte>((value >> (8U * i)) & 255U);
}

// Emit a canonical fmt + data pair independently of the source decoder.
Bytes wave(unsigned channels, unsigned bits, std::uint32_t frames, unsigned format = 1) {
    const auto stride = channels * bits / 8;
    const auto size = frames * stride;
    Bytes data(44 + size + (size & 1U));
    const auto tag = [&](std::size_t offset, std::string_view name) {
        for (char c : name)
            data.at(offset++) = static_cast<std::byte>(c);
    };
    tag(0, "RIFF");
    store(data, 4, static_cast<std::uint32_t>(data.size() - 8));
    tag(8, "WAVEfmt ");
    store(data, 16, 16);
    store(data, 20, format, 2);
    store(data, 22, channels, 2);
    store(data, 24, 48000);
    store(data, 28, 48000 * stride);
    store(data, 32, stride, 2);
    store(data, 34, bits, 2);
    tag(36, "data");
    store(data, 40, size);
    return data;
}

const AssetTargetProfile client{"development", AssetAudience::client};
AssetId audio_id() {
    return AssetId{take(StableId::parse("24000000-0000-4000-8000-000000000001"))};
}
Result<Bytes> convert(const Bytes& source, std::string_view settings = "{}",
                      const AssetTargetProfile& target = client, std::stop_token stop = {}) {
    AudioAssetImporter importer;
    const auto normalized = take(importer.normalize_settings(settings));
    return importer.import({audio_id(), "audio", source, normalized, target, {}, stop});
}
} // namespace

TEST_CASE("WAV channels stay interleaved and loop ends count frames", "[audio-asset]") {
    const AudioClip expected{48000, 2, {-.5F, .5F, 0.F, -.25F}, AudioLoop{1, 2}};
    for (unsigned bits : {8U, 16U, 24U, 32U}) {
        CAPTURE(bits);
        auto source = wave(2, bits, 2);
        // Set the most significant byte. Only PCM8 uses unsigned offset binary.
        const auto width = bits / 8;
        unsigned at = 43;
        for (unsigned value : {0xc0U, 0x40U, 0U, 0xe0U}) {
            at += width;
            source.at(at) = static_cast<std::byte>(bits == 8 ? value ^ 128U : value);
        }
        const auto prepared = take(convert(source, R"({"loop":{"end_frame":2,"begin_frame":1}})"));
        CHECK(take(load_audio_clip(prepared)) == expected);
        CHECK(prepared == take(prepare_audio_clip(expected)));
        CHECK_FALSE(convert(source, R"({"loop":{"begin_frame":1,"end_frame":3}})"));
    }
    AudioAssetImporter importer;
    CHECK(take(importer.normalize_settings("{ }")) == "{}");
    for (const auto* json : {R"({"loop":{"begin_frame":0,"end_frame":0}})",
                             R"({"loop":{"begin_frame":1.5,"end_frame":3}})",
                             R"({"loop":{"begin_frame":-1,"end_frame":3}})",
                             R"({"loop":{"end_frame":3}})", R"({"channels":1})"}) {
        CAPTURE(json);
        CHECK_FALSE(importer.normalize_settings(json));
    }
}

TEST_CASE("WAV validates samples and byte counts before publication", "[audio-asset]") {
    auto source = wave(1, 32, 1, 3);
    store(source, 44, std::bit_cast<std::uint32_t>(.625F));
    CHECK(take(load_audio_clip(take(convert(source)))) == AudioClip{48000, 1, {.625F}, {}});
    for (float bad : {1.25F, std::numeric_limits<float>::quiet_NaN()}) {
        store(source, 44, std::bit_cast<std::uint32_t>(bad));
        CHECK_FALSE(convert(source));
    }
    source = wave(1, 16, 2);
    CHECK_FALSE(convert(source, "{}", {"development", AssetAudience::server}));
    std::stop_source stop;
    stop.request_stop();
    CHECK_FALSE(convert(source, "{}", client, stop.get_token()));
    source.pop_back();
    CHECK_FALSE(convert(source));
    source = wave(2, 16, 2);
    store(source, 40, 7); // Seven PCM bytes plus padding cannot hold two stereo frames.
    CHECK_FALSE(convert(source));
    store(source, 40, 0xffffffffU);
    CHECK_FALSE(convert(source));
    CHECK_FALSE(convert(wave(1, 16, 2, 7)));
    CHECK_FALSE(convert(wave(3, 16, 2)));
    CHECK_FALSE(convert(wave(1, 8, 0)));
    // Each violates just one budget. PCM8 fits the input byte limit while
    // the PCM24 sample count would fit the prepared output.
    CHECK_FALSE(convert(wave(1, 8, 480001)));
    CHECK_FALSE(convert(wave(1, 24, 400000)));
}

TEST_CASE("Audio artifacts retain the client audience and normalized loop settings",
          "[audio-asset]") {
    AudioAssetImporter importer;
    const auto& info = importer.info();
    const auto settings =
        take(importer.normalize_settings(R"({"loop":{"end_frame":3,"begin_frame":1}})"));
    const auto source = wave(1, 8, 3);
    const auto payload = take(convert(source, settings));
    AssetArtifact artifact{audio_id(),
                           {},
                           info.kind,
                           AssetAudience::client,
                           client,
                           info.id,
                           info.version,
                           info.payload_version,
                           take(sha256(source)),
                           take(sha256(std::as_bytes(std::span{settings}))),
                           {},
                           take(sha256(payload)),
                           payload};
    REQUIRE(importer.validate_payload(artifact));
    artifact.audience = AssetAudience::shared;
    CHECK_FALSE(importer.validate_payload(artifact));
    artifact.audience = AssetAudience::client;
    constexpr std::string_view no_loop = "{}";
    artifact.settings_digest = take(sha256(std::as_bytes(std::span{no_loop})));
    CHECK_FALSE(importer.validate_payload(artifact));
}

TEST_CASE("Vorbis decodes one complete noise burst and rejects damaged streams", "[audio-asset]") {
    std::ifstream file{std::filesystem::path{SHARK_AUDIO_FIXTURE_DIR} / "burst.ogg",
                       std::ios::binary};
    Bytes source(4050);
    REQUIRE(file.read(reinterpret_cast<char*>(source.data()),
                      static_cast<std::streamsize>(source.size())));
    REQUIRE(file.peek() == std::char_traits<char>::eof());
    const auto prepared = take(convert(source));
    const auto clip = take(load_audio_clip(prepared));
    REQUIRE(clip.sample_rate == 16000);
    REQUIRE(clip.channels == 1);
    REQUIRE(clip.samples.size() == 2048);
    CHECK_FALSE(clip.loop);
    // Check timing and levels independently of the encoded bitstream's metadata.
    const auto rms = [&](std::size_t begin, std::size_t end) {
        double sum = 0;
        for (auto i = begin; i < end; ++i)
            sum += clip.samples[i] * clip.samples[i];
        return std::sqrt(sum / static_cast<double>(end - begin));
    };
    CHECK(rms(0, 256) < .001);
    CHECK(std::abs(rms(512, 1536) - .146) < .001);
    CHECK(rms(1792, 2048) < .001);
    CHECK(take(convert(source)) == prepared);
    // Keep the modified page checksums valid to reach the setup and length
    // checks. These two CRCs were computed independently for burst.ogg.
    auto changed = source;
    store(changed, 189 + 13, 65535, 3); // Oversized first codebook.
    store(changed, 58 + 22, 0x66c21210U);
    CHECK_FALSE(convert(changed));
    changed = source;
    store(changed, 3446 + 6, 10752); // Final granule exceeds the encoded frames.
    store(changed, 3446 + 22, 0x04ebec10U);
    CHECK_FALSE(convert(changed));
    auto chained = source;
    chained.insert(chained.end(), source.begin(), source.end());
    CHECK_FALSE(convert(chained));
    source.back() ^= std::byte{1}; // Invalid final page checksum.
    CHECK_FALSE(convert(source));
    source.pop_back();
    CHECK_FALSE(convert(source));
}

TEST_CASE("Prepared PCM checks lengths, loop bounds and samples after integrity", "[audio-asset]") {
    AudioClip clip{8000, 1, {-1.F, 1.F}, AudioLoop{0, 2}};
    const auto payload = take(prepare_audio_clip(clip));
    CHECK(take(load_audio_clip(payload)) == clip);
    auto bad = payload;
    bad.back() ^= std::byte{1};
    CHECK_FALSE(load_audio_clip(bad));
    bad = payload;
    bad[8] = std::byte{2};
    CHECK_FALSE(load_audio_clip(bad));
    for (std::size_t n = 0; n < payload.size(); ++n)
        REQUIRE_FALSE(load_audio_clip(std::span<const std::byte>{payload}.first(n)));
    const auto reject = [&](std::size_t offset, std::uint32_t value) {
        auto changed = payload;
        store(changed, offset, value);
        const auto hash = take(sha256(std::span<const std::byte>{changed}.subspan(44)));
        std::copy(hash.bytes.begin(), hash.bytes.end(), changed.begin() + 12);
        CHECK_FALSE(load_audio_clip(changed));
    };
    reject(44, 48001);       // Rate outside profile
    reject(48, 0);           // Channels
    reject(52, 0xffffffffU); // Frame count
    reject(56, 2);           // Empty loop
    reject(60, 3);           // End beyond final frame
    reject(64, 0x7fc00000U); // NaN
    clip.loop.reset();
    clip.samples.resize(audio_clip_maximum_samples);
    CHECK(prepare_audio_clip(clip));
    clip.samples.push_back(0);
    CHECK_FALSE(prepare_audio_clip(clip));
}
