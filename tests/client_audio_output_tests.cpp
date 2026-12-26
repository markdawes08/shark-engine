#include "audio_output_backend.hpp"

#include <shark/client/audio_output.hpp>
#include <shark/time.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <limits>
#include <stdexcept>
#include <utility>

namespace shark::client::detail {
struct AudioOutputTestAccess {
    static AudioOutput open(std::unique_ptr<AudioOutputBackend> backend, MonotonicClock& clock) {
        return AudioOutput(std::move(backend), &clock);
    }
};
} // namespace shark::client::detail

namespace {
using namespace shark;
using namespace shark::client;
using namespace std::chrono_literals;

struct Clock final : MonotonicClock {
    MonotonicTime time{};
    MonotonicTime now() noexcept override {
        return time;
    }
    Result<void> wait_for(MonotonicTime) override {
        throw std::logic_error("unexpected wait");
    }
};

struct Device final : client::detail::AudioOutputBackend {
    client::detail::AudioConsumer* worker{};
    int starts{}, stops{};
    bool available{true}, changed{}, quiet{true};

    void check_muted() noexcept {
        std::array stereo{1.F, 1.F};
        worker->render(stereo);
        quiet &= stereo[0] == 0 && stereo[1] == 0;
    }
    Result<std::string> start(client::detail::AudioConsumer& consumer) override {
        ++starts;
        if (!available)
            return Error{ErrorCode::capability_unavailable, "missing device"};
        worker = &consumer;
        check_muted();
        return std::string(changed ? "second" : "first");
    }
    Result<bool> current() override {
        if (!available)
            return Error{ErrorCode::capability_unavailable, "device lost"};
        return !std::exchange(changed, false);
    }
    void stop() noexcept override {
        ++stops;
        check_muted();
        worker = nullptr;
    }
};

struct Fixture {
    Clock clock;
    Device* device{};
    AudioOutput output;
    Fixture() : Fixture(std::make_unique<Device>()) {}
    explicit Fixture(std::unique_ptr<Device> backend)
        : device(backend.get()),
          output(client::detail::AudioOutputTestAccess::open(std::move(backend), clock)) {}
    const std::array<float, 4> samples{.5F, -.5F, .25F, -.25F};
};
} // namespace

TEST_CASE_METHOD(Fixture, "Output accepts complete blocks and wraps across variable callbacks",
                 "[audio-output]") {
    output.submit(std::array{std::numeric_limits<float>::quiet_NaN(), 0.F});
    output.submit(std::array{0.F});
    REQUIRE_FALSE(output.service());
    CHECK(device->starts == 0);
    std::array<float, 4096> block{};
    block.fill(.75F);
    for (int i = 0; i < 3; ++i)
        output.submit(block);
    output.submit(std::span{block}.first<4094>());
    output.submit(samples); // Only one free frame.
    REQUIRE_FALSE(output.service());
    CHECK(output.stats().queued_frames == 8191);
    CHECK(output.stats().dropped_frames == 3);
    std::array<float, 2> single{};
    device->worker->render(single);
    output.submit(samples); // Cross the end of the ring on both write and read.
    output.submit(samples);
    CHECK(output.stats().dropped_frames == 5);
    std::array<float, 16380> middle{};
    device->worker->render(middle);
    REQUIRE(std::ranges::all_of(middle, [](float v) { return v == .75F; }));
    std::array<float, 6> end{};
    device->worker->render(end);
    CHECK(end == std::array{.5F, -.5F, .25F, -.25F, 0.F, 0.F});
    CHECK(output.stats().nonzero_frames == 8193);
    CHECK(output.stats().queued_frames == 0);
    output.submit(samples);
    output.reset();
    output.reset();
    CHECK(device->quiet);
    CHECK(device->stops == 1);
    CHECK(output.stats().dropped_frames == 7);
    CHECK_FALSE(output.stats().active);
}

TEST_CASE_METHOD(Fixture, "Endpoint loss, reroute and stalls discard stale playback and recover",
                 "[audio-output]") {
    device->available = false;
    output.submit(samples);
    REQUIRE(output.service());
    output.submit(samples);
    CHECK(output.stats().dropped_frames == 4);
    clock.time += 999ms;
    CHECK_FALSE(output.service());
    CHECK(device->starts == 1);
    clock.time += 1ms;
    CHECK_FALSE(output.service()); // Retry without repeating the same warning.
    CHECK(device->starts == 2);
    device->available = true;
    clock.time += 1s;
    REQUIRE_FALSE(output.service());
    REQUIRE(output.stats().active);
    std::array<float, 4> received{};
    device->worker->render(received);
    CHECK(received == std::array<float, 4>{});
    output.submit(samples);
    device->worker->render(received);
    CHECK(received == samples);
    clock.time += 1s;
    CHECK_FALSE(output.service());
    CHECK(output.stats().generation == 1);

    output.submit(samples);
    device->changed = true;
    clock.time += 1s;
    REQUIRE_FALSE(output.service());
    CHECK(output.stats().generation == 2);
    CHECK(output.stats().queued_frames == 0);
    device->worker->render(received);
    CHECK(received == std::array<float, 4>{});
    device->available = false;
    output.submit(samples);
    clock.time += 1s;
    REQUIRE(output.service());
    CHECK_FALSE(output.stats().active);
    CHECK(output.stats().dropped_frames == 8);
    device->available = true;
    clock.time += 1s;
    REQUIRE_FALSE(output.service());
    CHECK(output.stats().generation == 3);
    clock.time += 1s;
    REQUIRE(output.service()); // Started, no callback progress.
    CHECK(device->stops == 3);
    output.reset();
    clock.time += 5s;
    CHECK_FALSE(output.service());
    CHECK(device->starts == 5);
    CHECK(device->quiet);
}
