#include "shark/client/audio_output.hpp"

#include "audio_output_backend.hpp"
#include "shark/client/audio_mixer.hpp"
#include "shark/time.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <thread>
#include <utility>

namespace shark::client {
#ifndef _WIN32
std::unique_ptr<detail::AudioOutputBackend> detail::make_audio_output_backend() {
    return {};
}
#endif

namespace {
constexpr std::size_t capacity = 8192;
constexpr auto channels = audio_mixer_channels;
constexpr auto probe_interval = std::chrono::seconds{1};
static_assert(std::atomic<std::uint64_t>::is_always_lock_free &&
              std::atomic<bool>::is_always_lock_free && channels == 2);
} // namespace

struct AudioOutput::Impl final : detail::AudioConsumer {
    const std::thread::id owner{std::this_thread::get_id()};
    SteadyMonotonicClock steady;
    MonotonicClock& clock;
    std::unique_ptr<detail::AudioOutputBackend> backend;
    std::array<float, capacity * channels> ring{};
    std::atomic<std::uint64_t> write{}, read{}, played{}, nonzero{}, silence{};
    std::atomic<bool> enabled{};
    AudioOutputStats state;
    bool requested{}, outage{};
    MonotonicTime last_probe{};
    std::uint64_t last_progress{};

    Impl(std::unique_ptr<detail::AudioOutputBackend> device, MonotonicClock* timer)
        : clock(timer ? *timer : steady), backend(std::move(device)) {}

    // Only the callback reads the published prefix. Release its space only
    // after copying both segments. The owner cannot reset until stop joins.
    void render(std::span<float> output) noexcept override {
        const auto frames = output.size() / channels;
        const auto first = read.load(std::memory_order_relaxed);
        const auto count =
            enabled.load(std::memory_order_acquire)
                ? std::min<std::size_t>(frames, write.load(std::memory_order_acquire) - first)
                : 0;
        const auto offset = first % capacity;
        const auto head = std::min(count, capacity - offset);
        std::copy_n(ring.data() + offset * channels, head * channels, output.data());
        std::copy_n(ring.data(), (count - head) * channels, output.data() + head * channels);
        std::ranges::fill(output.subspan(count * channels), 0.F);
        std::uint64_t signal{};
        for (std::size_t i = 0; i < count * channels; i += channels)
            signal += output[i] != 0.F || output[i + 1] != 0.F;
        nonzero.fetch_add(signal, std::memory_order_relaxed);
        played.fetch_add(count, std::memory_order_relaxed);
        silence.fetch_add(frames - count, std::memory_order_relaxed);
        read.store(first + count, std::memory_order_release);
    }

    void disconnect() noexcept {
        enabled.store(false, std::memory_order_release);
        if (backend && state.active)
            backend->stop();
        state.active = false;
        state.endpoint.clear();
        state.dropped_frames += write.load() - read.load();
        read.store(0);
        write.store(0);
    }

    std::optional<Error> unavailable(Error error) {
        disconnect();
        last_probe = clock.now();
        if (std::exchange(outage, true))
            return {};
        return error;
    }

    std::uint64_t progress() const noexcept {
        return played.load() + silence.load();
    }
};

AudioOutput::AudioOutput() : AudioOutput(detail::make_audio_output_backend(), nullptr) {}
AudioOutput::AudioOutput(std::unique_ptr<detail::AudioOutputBackend> backend, MonotonicClock* clock)
    : impl_(std::make_unique<Impl>(std::move(backend), clock)) {}
AudioOutput::~AudioOutput() {
    impl_->disconnect();
}

void AudioOutput::submit(std::span<const float> stereo) noexcept {
    auto& p = *impl_;
    if (std::this_thread::get_id() != p.owner)
        return;
    const auto frames = stereo.size() / channels;
    const auto start = p.write.load(std::memory_order_relaxed);
    const auto used = start - p.read.load(std::memory_order_acquire);
    if (!frames || stereo.size() % channels || frames > audio_mixer_maximum_frames || p.outage ||
        frames > capacity - used ||
        !std::all_of(stereo.begin(), stereo.end(), [](float s) { return std::abs(s) <= 1.F; })) {
        p.state.dropped_frames += frames;
        return;
    }
    const auto offset = start % capacity;
    const auto head = std::min(frames, capacity - offset);
    std::copy_n(stereo.data(), head * channels, p.ring.data() + offset * channels);
    std::copy_n(stereo.data() + head * channels, (frames - head) * channels, p.ring.data());
    p.write.store(start + frames, std::memory_order_release);
    p.requested = true;
}

void AudioOutput::reset() noexcept {
    auto& p = *impl_;
    if (std::this_thread::get_id() != p.owner)
        return;
    p.disconnect();
    p.requested = p.outage = false;
}

std::optional<Error> AudioOutput::service() {
    auto& p = *impl_;
    if (std::this_thread::get_id() != p.owner)
        return Error{ErrorCode::invalid_argument,
                     "Audio output requires its creating thread",
                     {.operation = "audio.output"}};
    if (!p.requested)
        return {};
    if (p.outage || p.state.active) {
        const auto now = p.clock.now();
        if (now - p.last_probe < probe_interval)
            return {};
        p.last_probe = now;
    }
    try {
        if (!p.backend)
            return p.unavailable({ErrorCode::capability_unavailable,
                                  "No playback backend",
                                  {.operation = "audio.output"}});
        if (p.state.active) {
            auto current = p.backend->current();
            if (!current)
                return p.unavailable(std::move(current).error());
            if (current.value()) {
                const auto frames = p.progress();
                if (frames == p.last_progress)
                    return p.unavailable({ErrorCode::capability_unavailable,
                                          "Playback callback stalled",
                                          {.operation = "audio.output"}});
                p.last_progress = frames;
                return {};
            }
            p.disconnect();
        }
        auto started = p.backend->start(p);
        if (!started)
            return p.unavailable(std::move(started).error());
        p.state.active = true;
        p.state.endpoint = std::move(started).value();
        ++p.state.generation;
        p.outage = false;
        p.last_probe = p.clock.now();
        p.last_progress = p.progress();
        p.enabled.store(true, std::memory_order_release);
        return {};
    } catch (...) {
        return p.unavailable({ErrorCode::execution_failed,
                              "Could not service playback",
                              {.operation = "audio.output"}});
    }
}

AudioOutputStats AudioOutput::stats() const {
    const auto& p = *impl_;
    if (std::this_thread::get_id() != p.owner)
        return {};
    auto snapshot = p.state;
    snapshot.queued_frames = p.write.load() - p.read.load();
    snapshot.played_frames = p.played.load();
    snapshot.nonzero_frames = p.nonzero.load();
    snapshot.silence_frames = p.silence.load();
    return snapshot;
}
} // namespace shark::client
