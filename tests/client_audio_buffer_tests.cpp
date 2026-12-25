#include "audio_buffer.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>

TEST_CASE("Client cursors retain independent prepared PCM and loop in source frames",
          "[audio-buffer]") {
    using shark::client::detail::AudioBuffer;
    const shark::AudioClip clip{16000, 2, {0, 0, 1, -1, .25F, -.5F, -1, 1}, shark::AudioLoop{1, 3}};
    auto prepared = shark::prepare_audio_clip(clip);
    REQUIRE(prepared);
    auto once = AudioBuffer::open(prepared.value(), false);
    auto repeat = AudioBuffer::open(prepared.value(), true);
    REQUIRE(once);
    REQUIRE(repeat);
    prepared.value().clear();
    CHECK_FALSE(AudioBuffer::open(prepared.value(), true));
    CHECK(once.value()->clip() == clip);

    std::array<float, 10> samples{};
    REQUIRE_FALSE(once.value()->read(std::span{samples}.first(3)));
    samples.fill(.75F);
    REQUIRE(once.value()->read(samples).value() == 4);
    CHECK(samples == std::array{0.F, 0.F, 1.F, -1.F, .25F, -.5F, -1.F, 1.F, .75F, .75F});
    CHECK(once.value()->read(samples).value() == 0);
    REQUIRE(repeat.value()->read(samples).value() == 5);
    CHECK(samples == std::array{0.F, 0.F, 1.F, -1.F, .25F, -.5F, 1.F, -1.F, .25F, -.5F});
    REQUIRE(repeat.value()->read(std::span{samples}.first(2)).value() == 1);
    CHECK(samples[0] == 1.F);
    CHECK(samples[1] == -1.F);
}
