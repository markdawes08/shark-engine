#include <shark/audio_clip.hpp>
#include <shark/client/audio_mixer.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <initializer_list>
#include <limits>
#include <memory>
#include <semaphore>
#include <span>
#include <thread>
#include <utility>
#include <vector>

namespace {
using namespace shark;
using namespace shark::client;

template <typename T> T take(Result<T> result) {
    if (!result)
        FAIL(result.error().context.operation << " " << result.error().message);
    return std::move(result).value();
}

std::shared_ptr<const AudioSound> sound(const AudioClip& clip) {
    const auto bytes = take(prepare_audio_clip(clip));
    return take(AudioSound::load(bytes));
}

void check_mono(AudioMixer& mixer, std::initializer_list<float> frames) {
    std::vector<float> expected;
    for (const auto frame : frames) {
        expected.push_back(frame);
        expected.push_back(frame);
    }
    std::vector<float> output(expected.size(), .875F);
    REQUIRE(mixer.render(output) == AudioRenderStatus::ok);
    CHECK(output == expected);
}
} // namespace

TEST_CASE("Stereo voices sum before final clipping and leave silence after the last frame",
          "[audio-mixer]") {
    auto mixer = take(AudioMixer::create());
    const auto pair = sound({48000, 2, {1, -1, .25F, .5F}});
    REQUIRE(mixer->play(pair));
    REQUIRE(mixer->play(pair));
    REQUIRE(mixer->play(sound({48000, 2, {-.75F, .75F, .125F, -.75F}})));
    std::array<float, 6> output{};
    output.fill(-1.F);
    REQUIRE(mixer->render(output) == AudioRenderStatus::ok);
    // Clamping after the second voice instead would yield +.25 and -.25.
    CHECK(output == std::array{1.F, -1.F, .625F, .25F, 0.F, 0.F});
    CHECK(take(mixer->collect()) == 3);
}

TEST_CASE("Shared PCM keeps independent fractional cursors through pause, mute and stop",
          "[audio-mixer]") {
    auto mixer = take(AudioMixer::create());
    const auto clip = sound({24000, 1, {0, 1, -1}});
    const auto first = take(mixer->play(clip));
    check_mono(*mixer, {0});
    REQUIRE(mixer->pause(first));
    REQUIRE(mixer->set_volume(first, .5F));
    const auto second = take(mixer->play(clip, {.25F, false}));
    check_mono(*mixer, {0, .125F});
    const auto paused = take(mixer->status(first));
    CHECK(paused.state == AudioVoiceState::paused);
    CHECK(paused.source_frame == 0);
    CHECK(paused.volume == .5F);
    CHECK(take(mixer->status(second)).source_frame == 1);

    REQUIRE(mixer->resume(first));
    REQUIRE(mixer->set_volume(second, 0.F));
    check_mono(*mixer, {.25F, .5F});
    CHECK(take(mixer->status(second)).source_frame == 2);
    REQUIRE(mixer->stop(first));
    CHECK(take(mixer->status(first)).stop_requested);
    REQUIRE(mixer->set_volume(second, .5F));
    check_mono(*mixer, {-.5F, -.5F, 0});
    CHECK(take(mixer->status(first)).state == AudioVoiceState::stopped);
    CHECK(take(mixer->status(second)).state == AudioVoiceState::finished);
}

TEST_CASE("Interpolation follows loop boundaries and can return from the tail", "[audio-mixer]") {
    auto mixer = take(AudioMixer::create());
    const auto clip = sound({24000, 1, {0, .5F, 1, -1, .25F}, AudioLoop{1, 3}});
    const auto voice = take(mixer->play(clip, {1.F, true}));
    // At source position 2.5, blend the last loop frame with the first.
    check_mono(*mixer, {0, .25F, .5F, .75F, 1, .75F});
    CHECK(take(mixer->status(voice)).source_frame == 1);
    REQUIRE(mixer->set_looping(voice, false));
    check_mono(*mixer, {.5F, .75F, 1, 0, -1, -.375F});
    const auto tail = take(mixer->status(voice));
    CHECK(tail.source_frame == 4);
    CHECK_FALSE(tail.looping);
    REQUIRE(mixer->set_looping(voice, true));
    check_mono(*mixer, {.5F, .75F, 1, .75F});
    CHECK(take(mixer->status(voice)).looping);
    REQUIRE(mixer->stop(voice));
    REQUIRE(mixer->play(sound({48000, 1, {.375F, -.25F}}), {1.F, true}));
    check_mono(*mixer, {.375F, -.25F, .375F, -.25F, .375F});
}

TEST_CASE("147 source frames at 44.1 kHz fill exactly 160 output frames across blocks",
          "[audio-mixer]") {
    AudioClip ramp{44100, 1, {}};
    for (unsigned i = 0; i < 147; ++i)
        ramp.samples.push_back(static_cast<float>(i) / 256.F);
    const auto clip = sound(ramp);
    auto mixer = take(AudioMixer::create());
    const auto whole = take(mixer->play(clip));
    std::array<float, 320> output{};
    REQUIRE(mixer->render(output) == AudioRenderStatus::ok);
    CHECK(take(mixer->status(whole)).state == AudioVoiceState::finished);
    CHECK(output[20] == 9.1875F / 256.F);
    CHECK(output[161] == 73.5F / 256.F);
    CHECK(output[319] == 146.F / 256.F);

    const auto split = take(mixer->play(clip));
    std::array<float, 320> pieces{};
    auto remaining = std::span<float>{pieces};
    for (const auto frames : {1U, 13U, 91U, 54U}) {
        REQUIRE(mixer->render(remaining.first(2 * frames)) == AudioRenderStatus::ok);
        remaining = remaining.subspan(2 * frames);
    }
    CHECK(take(mixer->status(split)).state == AudioVoiceState::playing);
    REQUIRE(mixer->render(remaining) == AudioRenderStatus::ok);
    CHECK(pieces == output);
    CHECK(take(mixer->status(split)).state == AudioVoiceState::finished);
}

TEST_CASE("Invalid gain and output spans preserve queued audio and destination samples",
          "[audio-mixer]") {
    auto mixer = take(AudioMixer::create());
    REQUIRE_FALSE(AudioSound::load({}));
    REQUIRE_FALSE(mixer->play(nullptr));
    const auto clip = sound({48000, 1, {1, -1}});
    const auto voice = take(mixer->play(clip, {.5F, false}));
    for (const auto invalid : {-1.F, 1.01F, std::numeric_limits<float>::infinity(),
                               std::numeric_limits<float>::quiet_NaN()}) {
        CHECK_FALSE(mixer->play(clip, {invalid, false}));
        CHECK_FALSE(mixer->set_volume(voice, invalid));
    }
    std::vector<float> output(2 * (audio_mixer_maximum_frames + 1), .25F);
    CHECK(mixer->render({}) == AudioRenderStatus::invalid_block);
    CHECK(mixer->render(std::span{output}.first(3)) == AudioRenderStatus::invalid_block);
    CHECK(mixer->render(output) == AudioRenderStatus::invalid_block);
    CHECK(std::ranges::all_of(output, [](float sample) { return sample == .25F; }));
    CHECK(take(mixer->status(voice)).state == AudioVoiceState::queued);
    check_mono(*mixer, {.5F, -.5F, 0});
}

TEST_CASE("Owners retain finished clips until collection and release queued clips on close",
          "[audio-mixer]") {
    auto mixer = take(AudioMixer::create());
    auto clip = sound({48000, 1, {.25F}});
    const std::weak_ptr<const AudioSound> finished = clip;
    REQUIRE(mixer->play(clip));
    clip.reset();
    CHECK_FALSE(finished.expired());
    check_mono(*mixer, {.25F, 0});
    CHECK_FALSE(finished.expired());
    CHECK(take(mixer->collect()) == 1);
    CHECK(finished.expired());

    clip = sound({48000, 1, {1}});
    const std::weak_ptr<const AudioSound> pending = clip;
    REQUIRE(mixer->play(clip, {1.F, true}));
    check_mono(*mixer, {1, 1});
    REQUIRE(mixer->play(clip));
    clip.reset();
    REQUIRE(mixer->close());
    CHECK(pending.expired());
    std::array<float, 2> output{1.F, 1.F};
    CHECK(mixer->render(output) == AudioRenderStatus::closed);
    CHECK(output == std::array{0.F, 0.F});
}

TEST_CASE("Pool exhaustion, replacement and stop-all preserve handle and FIFO boundaries",
          "[audio-mixer]") {
    auto mixer = take(AudioMixer::create());
    const auto clip = sound({48000, 1, {.015625F}});
    std::array<AudioVoiceHandle, audio_mixer_maximum_voices> voices{};
    for (auto& handle : voices)
        handle = take(mixer->play(clip, {1.F, true}));
    CHECK_FALSE(mixer->play(clip));
    check_mono(*mixer, {.5F});
    const auto first = voices.front();
    auto other = take(AudioMixer::create());
    const auto foreign = take(other->play(clip));
    CHECK_FALSE(mixer->stop(foreign));
    CHECK_FALSE(mixer->status({}));
    REQUIRE(mixer->stop(first));
    CHECK_FALSE(mixer->resume(first));
    CHECK_FALSE(mixer->play(clip));
    check_mono(*mixer, {.484375F});
    const auto replacement = take(mixer->play(clip, {1.F, true}));
    CHECK(replacement.slot == first.slot);
    CHECK(replacement.generation != first.generation);
    CHECK_FALSE(mixer->stop(first));
    CHECK_FALSE(mixer->status(first));
    check_mono(*mixer, {.5F});

    REQUIRE(mixer->pause(replacement));
    REQUIRE(mixer->stop_all());
    check_mono(*mixer, {0});
    CHECK(take(mixer->collect()) == voices.size());
    CHECK_FALSE(mixer->status(replacement));
    REQUIRE(mixer->play(clip));
    REQUIRE(mixer->stop_all());
    const auto survivor = take(mixer->play(clip, {.5F, true}));
    check_mono(*mixer, {.0078125F});
    CHECK(take(mixer->status(survivor)).state == AudioVoiceState::playing);
    REQUIRE(mixer->close());
    REQUIRE(mixer->close());
    CHECK_FALSE(mixer->play(clip));
    CHECK_FALSE(mixer->status(survivor));
}

TEST_CASE("A full command queue rejects atomically and a stop can be retried", "[audio-mixer]") {
    const auto clip = sound({8000, 1, {.25F, -.5F, 1.F}, AudioLoop{1, 2}});
    auto mixer = take(AudioMixer::create());
    const auto voice = take(mixer->play(clip, {1.F, true}));
    for (std::size_t i = 1; i < audio_mixer_maximum_commands; ++i)
        REQUIRE(mixer->set_volume(voice, i % 2 ? .5F : .25F));
    CHECK_FALSE(mixer->stop(voice));
    CHECK_FALSE(mixer->stop_all());
    CHECK_FALSE(mixer->play(clip));
    CHECK_FALSE(take(mixer->status(voice)).stop_requested);
    std::array<float, audio_mixer_maximum_frames * 2> block{};
    REQUIRE(mixer->render(block) == AudioRenderStatus::ok);
    CHECK(block.front() == .125F);
    CHECK(
        std::all_of(block.begin() + 12, block.end(), [](float sample) { return sample == -.25F; }));
    REQUIRE(mixer->stop(voice));
    check_mono(*mixer, {0});
    CHECK(take(mixer->collect()) == 1);
    CHECK(take(mixer->collect()) == 0);
}

TEST_CASE("One owner reuses a slot while a second thread consumes blocks", "[audio-mixer]") {
    auto mixer = take(AudioMixer::create());
    const auto clip = sound({48000, 1, {.5F}});
    std::binary_semaphore request{0}, done{0};
    bool rejected{};
    std::array<float, 2> output{};
    AudioRenderStatus result{};
    std::jthread callback([&](std::stop_token stop) {
        rejected = !mixer->play(clip) && !mixer->stop_all() && !mixer->collect() && !mixer->close();
        for (;;) {
            request.acquire();
            if (stop.stop_requested())
                return;
            result = mixer->render(output);
            done.release();
        }
    });
    // A control racing the last frame may be queued or rejected as already
    // finished. Neither outcome may change the next generation's samples.
    bool correct = true;
    for (int i = 0; i < 256; ++i) {
        const auto played = mixer->play(clip);
        if (!played) {
            correct = false;
            break;
        }
        request.release();
        const auto muted = mixer->set_volume(played.value(), 0.F);
        done.acquire();
        const auto observed = mixer->status(played.value());
        correct = correct && result == AudioRenderStatus::ok && observed &&
                  observed.value().state == AudioVoiceState::finished && output[0] == output[1] &&
                  (output[0] == .5F || (muted && output[0] == 0.F)) &&
                  output[0] == .5F * observed.value().volume;
    }
    callback.request_stop();
    request.release();
    callback.join();
    CHECK(rejected);
    CHECK(correct);
    check_mono(*mixer, {0});
    CHECK(take(mixer->collect()) == 1);
}
