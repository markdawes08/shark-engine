#include <shark/audio_clip.hpp>
#include <shark/client/audio_mixer.hpp>
#include <shark/client/audio_output.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <utility>

namespace {
using namespace shark;
using namespace shark::client;
using namespace std::chrono_literals;

template <typename T> T take(Result<T> result) {
    if (!result)
        throw std::runtime_error(result.error().message);
    return std::move(result).value();
}

auto diagnostic(bool tone) {
    constexpr auto rate = audio_mixer_sample_rate;
    AudioClip clip{rate, 1, {}};
    clip.samples.resize(rate * 3 / 10);
    if (tone) {
        constexpr std::size_t fade = rate / 100;
        for (std::size_t i = 0; i < clip.samples.size(); ++i) {
            const auto edge = std::min({i, clip.samples.size() - 1 - i, fade});
            const auto phase = 2.0 * std::numbers::pi * 440.0 * static_cast<double>(i) / rate;
            const auto gain = .02F * static_cast<float>(edge) / static_cast<float>(fade);
            clip.samples[i] = gain * static_cast<float>(std::sin(phase));
        }
    }
    const auto bytes = take(prepare_audio_clip(clip));
    return take(AudioSound::load(bytes));
}

std::uint64_t cycle(AudioOutput& output, bool tone, bool restart) {
    auto mixer = take(AudioMixer::create());
    take(mixer->play(diagnostic(tone)));
    const auto before = output.stats();
    constexpr std::size_t frames = 800;
    std::array<float, frames * audio_mixer_channels> block{};
    const auto target = restart ? 6 * frames : 75 * frames;
    std::size_t submitted{};
    using Clock = std::chrono::steady_clock;
    const auto deadline = Clock::now() + 5s;
    auto earliest_stop = Clock::now();
    auto state = before;
    do {
        while (submitted < target && state.queued_frames + frames <= 3 * frames) {
            if (mixer->render(block) != AudioRenderStatus::ok)
                throw std::runtime_error("Mixer render failed");
            output.submit(block);
            submitted += frames;
            state = output.stats();
        }
        if (auto error = output.service())
            throw std::runtime_error(error->message);
        if (!state.active && !restart)
            earliest_stop = Clock::now() + 1100ms;
        state = output.stats();
        if (!state.active || state.endpoint.empty() ||
            state.dropped_frames != before.dropped_frames)
            throw std::runtime_error("Playback stopped or dropped submitted frames");
        if (Clock::now() > deadline)
            throw std::runtime_error("Timed out waiting for playback callbacks");
        if (submitted == target && state.played_frames == before.played_frames + target &&
            !state.queued_frames && Clock::now() >= earliest_stop)
            break;
        std::this_thread::sleep_for(3ms);
    } while (true);
    std::cout << (tone ? "tone" : "silent") << " endpoint=" << std::quoted(state.endpoint)
              << " generation=" << state.generation << " played_frames=" << state.played_frames
              << " nonzero_frames=" << state.nonzero_frames
              << " dropped_frames=" << state.dropped_frames
              << " silence_frames=" << state.silence_frames << '\n';
    if ((state.nonzero_frames > before.nonzero_frames) != tone)
        throw std::runtime_error("Unexpected callback signal");
    output.reset();
    const auto reset = output.stats();
    if (reset.active || reset.queued_frames)
        throw std::runtime_error("Playback remained active after reset");
    return state.generation;
}
} // namespace

int main(int argc, char** argv) {
    const std::string_view mode = argc == 2 ? argv[1] : "";
    if (mode != "--silent" && mode != "--tone") {
        std::cerr << "Expected --silent or --tone\n";
        return 2;
    }
    try {
        AudioOutput output;
        const auto first = cycle(output, mode == "--tone", false);
        if (cycle(output, false, true) <= first)
            throw std::runtime_error("Restart did not advance the output generation");
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Audio device probe failed: " << error.what() << '\n';
        return 1;
    }
}
