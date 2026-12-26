#include "shark/client/audio_mixer.hpp"

#include "audio_buffer.hpp"
#include "shark/client/scene_audio.hpp"

#include <miniaudio.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <limits>
#include <thread>
#include <utility>

namespace shark::client {
namespace {
using State = AudioVoiceState;
using Buffer = detail::AudioBuffer;
constexpr auto rate = audio_mixer_sample_rate;
constexpr auto channels = audio_mixer_channels;
static_assert(audio_clip_maximum_rate <= rate && channels == 2);
static_assert(std::has_single_bit(audio_mixer_maximum_commands));
static_assert(std::atomic<std::uint64_t>::is_always_lock_free);

bool terminal(State state) noexcept {
    return state == State::stopped || state == State::finished || state == State::faulted;
}
bool valid_volume(float value) noexcept {
    return value >= 0.F && value <= 1.F;
}

std::uint64_t fresh_id() noexcept {
    static std::atomic<std::uint64_t> next{1};
    auto value = next.load(std::memory_order_relaxed);
    while (value != std::numeric_limits<std::uint64_t>::max())
        if (next.compare_exchange_weak(value, value + 1, std::memory_order_relaxed))
            return value;
    return 0;
}

// A single word gives the owner a coherent playback observation without a retry
// loop. Low to high: volume bits, 24-bit source index, 7-bit state and loop flag.
static_assert(audio_clip_maximum_samples < (1U << 24));
std::uint64_t pack(State state, std::uint32_t frame, AudioPlayback playback) noexcept {
    return std::bit_cast<std::uint32_t>(playback.volume) | (std::uint64_t{frame} << 32) |
           (static_cast<std::uint64_t>(state) << 56) |
           (static_cast<std::uint64_t>(playback.looping) << 63);
}

struct Slot {
    // Owner-only fields. An accepted start lends the buffer to the consumer until
    // the terminal release store or exclusive shutdown.
    std::unique_ptr<Buffer> buffer;
    std::uint64_t generation{};
    bool stop_requested{};
    AudioPlayback submitted{};
    bool submitted_paused{};
    std::atomic<std::uint64_t> observation{};

    AudioVoiceStatus status() const noexcept {
        const auto bits = observation.load(std::memory_order_acquire);
        return {static_cast<State>((bits >> 56) & 0x7fU),
                static_cast<std::uint32_t>(bits >> 32) & 0xffffffU,
                std::bit_cast<float>(static_cast<std::uint32_t>(bits)), (bits >> 63) != 0,
                stop_requested};
    }
};

enum class Action { start, restart, pause, resume, volume, loop, stop, stop_all };
struct Command {
    Action action;
    AudioVoiceHandle handle{};
    AudioPlayback playback{};
    Buffer* buffer{};
};

// Single producer and single consumer. Each block consumes one snapshot even
// if the producer refills the queue while samples are being mixed.
struct Commands {
    std::array<Command, audio_mixer_maximum_commands> entries{};
    std::atomic<std::uint64_t> head{}, tail{};

    std::size_t available() const noexcept {
        const auto used =
            tail.load(std::memory_order_relaxed) - head.load(std::memory_order_acquire);
        return entries.size() - used;
    }
    bool full() const noexcept {
        return !available();
    }
    void publish(std::span<const Command> batch) noexcept {
        auto index = tail.load(std::memory_order_relaxed);
        for (const auto& command : batch)
            entries[index++ % entries.size()] = command;
        tail.store(index, std::memory_order_release);
    }
    void push(Command command) noexcept {
        publish({&command, 1});
    }
};

struct Voice {
    Buffer* buffer{};
    std::uint64_t generation{};
    AudioPlayback playback{};
    State state{State::playing};
    std::uint32_t frame{};
    std::uint32_t phase{}; // Fractional source frame in units of 1/48000.

    void set_looping(bool enabled) noexcept {
        playback.looping = enabled;
        const auto& loop = buffer->clip().loop;
        if (enabled && loop && frame >= loop->end_frame) {
            frame = loop->begin_frame;
            phase = 0;
        }
    }
};

struct Scratch {
    std::array<float, (audio_mixer_maximum_frames + 1) * channels> source{};
    std::array<float, audio_mixer_maximum_frames * channels> stereo{};

    // A checked source can advance by at most one frame per output frame.
    // Fetch one extra sample for interpolation across the real loop boundary.
    bool mix(Voice& voice, std::span<float> output) noexcept {
        const auto& clip = voice.buffer->clip();
        const auto count = output.size() / channels;
        const auto total = static_cast<std::uint32_t>(clip.samples.size() / clip.channels);
        const auto loop = voice.playback.looping && clip.loop ? *clip.loop : AudioLoop{0, total};
        const auto needed = (voice.phase + (count - 1) * clip.sample_rate) / rate + 2;
        std::size_t read{};
        if (!voice.buffer->read_at(voice.frame, voice.playback.looping,
                                   std::span{source}.first(needed * clip.channels), read) ||
            read != (voice.playback.looping ? needed
                                            : std::min<std::size_t>(needed, total - voice.frame)))
            return false;

        std::size_t offset{};
        std::size_t produced{};
        while (produced < count) {
            const auto current = offset * clip.channels;
            const auto next = std::min(offset + 1, read - 1) * clip.channels;
            const float fraction = static_cast<float>(voice.phase) / static_cast<float>(rate);
            for (std::size_t c = 0; c < channels; ++c) {
                const auto channel = clip.channels == 1 ? 0 : c;
                const float value = source[current + channel];
                stereo[produced * channels + c] =
                    value + (source[next + channel] - value) * fraction;
            }
            ++produced;
            voice.phase += clip.sample_rate;
            if (voice.phase >= rate) {
                voice.phase -= rate;
                ++offset;
                if (++voice.frame == loop.end_frame) {
                    if (!voice.playback.looping) {
                        voice.state = State::finished;
                        break;
                    }
                    voice.frame = loop.begin_frame;
                }
            }
        }
        return ma_mix_pcm_frames_f32(output.data(), stereo.data(), produced, channels,
                                     voice.playback.volume) == MA_SUCCESS;
    }
};

Error conflict(const char* message) {
    return {ErrorCode::conflict, message, {"audio.mixer"}};
}
Error pressure() {
    return conflict("Audio command queue is full");
}
} // namespace

struct AudioMixer::Impl {
    const std::thread::id owner{std::this_thread::get_id()};
    const std::uint64_t id;
    bool closed{};
    std::atomic_flag rendering{};
    Commands commands;
    std::array<Slot, audio_mixer_maximum_voices> slots{};
    // Only the consumer accesses these while open.
    std::array<Voice, audio_mixer_maximum_voices> voices{};
    Scratch scratch;

    explicit Impl(std::uint64_t identity) : id(identity) {}

    Result<void> check_owner() const {
        if (owner != std::this_thread::get_id())
            return conflict("Audio control requires the creating thread");
        if (closed)
            return conflict("Audio mixer is closed");
        return {};
    }
    Result<Slot*> find(AudioVoiceHandle voice) {
        if (auto checked = check_owner(); !checked)
            return std::move(checked).error();
        if (voice.mixer != id || voice.slot >= slots.size() || !slots[voice.slot].buffer ||
            slots[voice.slot].generation != voice.generation)
            return Error{ErrorCode::invalid_id, "Stale or foreign audio voice", {"audio.voice"}};
        return &slots[voice.slot];
    }
    Result<void> control(AudioVoiceHandle voice, Action action, AudioPlayback value = {}) {
        auto found = find(voice);
        if (!found)
            return std::move(found).error();
        auto& slot = *found.value();
        if (slot.stop_requested || terminal(slot.status().state))
            return conflict("Audio voice has ended or is stopping");
        if (commands.full())
            return pressure();
        if (action == Action::stop)
            slot.stop_requested = true;
        commands.push({action, voice, value});
        return {};
    }

    void apply(const Command& command) noexcept {
        if (command.action == Action::stop_all) {
            for (auto& voice : voices)
                if (voice.buffer)
                    voice.state = State::stopped;
            return;
        }
        auto& voice = voices[command.handle.slot];
        if (command.action == Action::start) {
            voice = Voice{command.buffer, command.handle.generation, command.playback};
            return;
        }
        // A control accepted during the last block may race natural completion.
        if (!voice.buffer || voice.generation != command.handle.generation ||
            voice.state == State::stopped)
            return;
        switch (command.action) {
        case Action::restart:
            voice = Voice{voice.buffer, command.handle.generation, command.playback};
            break;
        case Action::pause:
            voice.state = State::paused;
            break;
        case Action::resume:
            voice.state = State::playing;
            break;
        case Action::volume:
            voice.playback.volume = command.playback.volume;
            break;
        case Action::loop:
            voice.set_looping(command.playback.looping);
            break;
        case Action::stop:
            voice.state = State::stopped;
            break;
        default:
            break;
        }
    }

    AudioRenderStatus mix(std::span<float> output) noexcept {
        auto head = commands.head.load(std::memory_order_relaxed);
        const auto end = commands.tail.load(std::memory_order_acquire);
        for (; head != end; ++head)
            apply(commands.entries[head % commands.entries.size()]);
        commands.head.store(end, std::memory_order_release);

        auto result = AudioRenderStatus::ok;
        for (std::size_t i = 0; i < voices.size(); ++i) {
            auto& voice = voices[i];
            if (!voice.buffer)
                continue;
            if (voice.state == State::playing && !scratch.mix(voice, output)) {
                voice.state = State::faulted;
                result = AudioRenderStatus::voice_fault;
            }
            const auto observation = pack(voice.state, voice.frame, voice.playback);
            if (terminal(voice.state))
                voice = {};
            slots[i].observation.store(observation, std::memory_order_release);
        }
        ma_clip_samples_f32(output.data(), output.data(), output.size());
        return result;
    }
};

AudioMixer::AudioMixer(std::uint64_t id) : impl_(std::make_unique<Impl>(id)) {}
AudioMixer::~AudioMixer() = default;

Result<std::unique_ptr<AudioMixer>> AudioMixer::create() {
    const auto id = fresh_id();
    if (!id)
        return conflict("Audio mixer identities exhausted");
    try {
        return std::unique_ptr<AudioMixer>{new AudioMixer{id}};
    } catch (...) {
        return Error{ErrorCode::execution_failed, "Cannot allocate audio mixer", {"audio.create"}};
    }
}

Result<AudioVoiceHandle> AudioMixer::play(std::shared_ptr<const AudioSound> sound,
                                          AudioPlayback playback) {
    if (auto checked = impl_->check_owner(); !checked)
        return std::move(checked).error();
    if (!sound || !valid_volume(playback.volume))
        return Error{
            ErrorCode::invalid_argument, "Expected a sound and volume in [0, 1]", {"audio.play"}};
    if (impl_->commands.full())
        return pressure();
    for (std::uint32_t i = 0; i < impl_->slots.size(); ++i) {
        auto& slot = impl_->slots[i];
        if (slot.generation == std::numeric_limits<std::uint64_t>::max() ||
            (slot.buffer && !terminal(slot.status().state)))
            continue;
        auto buffer = Buffer::bind(std::move(sound), playback.looping);
        if (!buffer)
            return std::move(buffer).error();
        slot.buffer = std::move(buffer).value();
        slot.stop_requested = false;
        const AudioVoiceHandle handle{impl_->id, i, ++slot.generation};
        slot.observation.store(pack(State::queued, 0, playback), std::memory_order_relaxed);
        impl_->commands.push({Action::start, handle, playback, slot.buffer.get()});
        return handle;
    }
    return conflict("Audio voice pool is full");
}

Result<void> AudioMixer::check_owner() const {
    return impl_->check_owner();
}

// SceneAudio exclusively owns this mixer. Prepare every allocation and all
// capacity checks before publishing a complete frame to the existing consumer.
Result<void> AudioMixer::sync_sources(std::span<SceneAudioSource> sources,
                                      std::span<const SceneAudioClip> clips) {
    // A retained voice uses at most volume, loop and pause. Each other slot
    // receives a stop or start, with an optional initial pause.
    std::array<Command, 3 * audio_mixer_maximum_voices> batch{};
    std::array<std::unique_ptr<Buffer>, audio_mixer_maximum_voices> prepared{};
    std::array<bool, audio_mixer_maximum_voices> occupied{};
    std::size_t count{};
    for (std::uint32_t i = 0; i < impl_->slots.size(); ++i) {
        const auto& slot = impl_->slots[i];
        if (!slot.buffer)
            continue;
        const AudioVoiceHandle handle{impl_->id, i, slot.generation};
        const auto found = std::find_if(sources.begin(), sources.end(),
                                        [&](const auto& source) { return source.voice == handle; });
        const auto last = slot.status();
        if (terminal(last.state)) {
            if (found != sources.end())
                found->voice.reset();
            continue;
        }
        occupied[i] = true;
        if (slot.stop_requested)
            continue;
        if (found == sources.end()) {
            batch[count++] = {Action::stop, handle};
            continue;
        }
        if (found->pending_start && !found->restart)
            return conflict("Audio source is already playing");
    }
    // Compare controls with the previous
    // submission, not an observation which can lag behind queued commands.
    for (auto& source : sources) {
        const AudioPlayback playback{source.gain, source.looping};
        if (source.voice) {
            const auto& slot = impl_->slots[source.voice->slot];
            if (source.restart) {
                batch[count++] = {Action::restart, *source.voice, playback};
                source.pending_start = false;
            } else {
                if (slot.submitted.volume != playback.volume)
                    batch[count++] = {Action::volume, *source.voice, playback};
                if (slot.submitted.looping != playback.looping)
                    batch[count++] = {Action::loop, *source.voice, playback};
            }
            if (source.paused != (!source.restart && slot.submitted_paused))
                batch[count++] = {source.paused ? Action::pause : Action::resume, *source.voice,
                                  playback};
            source.restart = false;
            continue;
        }
        if (!source.pending_start)
            continue;
        for (std::uint32_t i = 0; i < occupied.size(); ++i) {
            const auto& slot = impl_->slots[i];
            if (occupied[i] || slot.generation == std::numeric_limits<std::uint64_t>::max())
                continue;
            const auto clip = std::find_if(clips.begin(), clips.end(), [&](const auto& value) {
                return value.id == source.clip;
            });
            if (clip == clips.end())
                return Error{ErrorCode::invalid_id, "Missing scene sound", {"audio.scene"}};
            auto bound = Buffer::bind(clip->sound, playback.looping);
            if (!bound)
                return std::move(bound).error();
            prepared[i] = std::move(bound).value();
            occupied[i] = true;
            source.pending_start = false;
            source.voice = AudioVoiceHandle{impl_->id, i, slot.generation + 1};
            batch[count++] = {Action::start, *source.voice, playback, prepared[i].get()};
            if (source.paused)
                batch[count++] = {Action::pause, *source.voice, playback};
            source.restart = false;
            break;
        }
    }
    if (count > impl_->commands.available())
        return pressure();
    for (std::size_t i = 0; i < occupied.size(); ++i)
        if (!occupied[i])
            impl_->slots[i].buffer.reset();
    const auto commands = std::span{batch}.first(count);
    for (const auto& command : commands) {
        auto& slot = impl_->slots[command.handle.slot];
        if (command.action == Action::stop) {
            slot.stop_requested = true;
            continue;
        }
        slot.submitted = command.playback;
        if (command.action == Action::pause)
            slot.submitted_paused = true;
        else if (command.action != Action::volume && command.action != Action::loop)
            slot.submitted_paused = false;
        if (command.action == Action::start) {
            slot.buffer = std::move(prepared[command.handle.slot]);
            slot.generation = command.handle.generation;
            slot.stop_requested = false;
            slot.observation.store(pack(State::queued, 0, command.playback),
                                   std::memory_order_relaxed);
        }
    }
    impl_->commands.publish(commands);
    return {};
}

Result<void> AudioMixer::pause(AudioVoiceHandle voice) {
    return impl_->control(voice, Action::pause);
}
Result<void> AudioMixer::resume(AudioVoiceHandle voice) {
    return impl_->control(voice, Action::resume);
}
Result<void> AudioMixer::set_volume(AudioVoiceHandle voice, float volume) {
    if (!valid_volume(volume))
        return Error{ErrorCode::invalid_argument, "Volume must be in [0, 1]", {"audio.volume"}};
    return impl_->control(voice, Action::volume, {volume, false});
}
Result<void> AudioMixer::set_looping(AudioVoiceHandle voice, bool looping) {
    return impl_->control(voice, Action::loop, {1.F, looping});
}
Result<void> AudioMixer::stop(AudioVoiceHandle voice) {
    return impl_->control(voice, Action::stop);
}
Result<void> AudioMixer::stop_all() {
    if (auto checked = impl_->check_owner(); !checked)
        return std::move(checked).error();
    if (impl_->commands.full())
        return pressure();
    for (auto& slot : impl_->slots)
        if (slot.buffer && !terminal(slot.status().state))
            slot.stop_requested = true;
    impl_->commands.push({Action::stop_all});
    return {};
}

Result<AudioVoiceStatus> AudioMixer::status(AudioVoiceHandle voice) const {
    auto found = impl_->find(voice);
    if (!found)
        return std::move(found).error();
    return found.value()->status();
}

Result<std::size_t> AudioMixer::collect() {
    if (auto checked = impl_->check_owner(); !checked)
        return std::move(checked).error();
    std::size_t count{};
    for (auto& slot : impl_->slots)
        if (slot.buffer && terminal(slot.status().state)) {
            slot.buffer.reset();
            ++count;
        }
    return count;
}

Result<void> AudioMixer::close() {
    if (impl_->owner != std::this_thread::get_id())
        return conflict("Audio close requires the creating thread");
    if (impl_->rendering.test_and_set(std::memory_order_acquire))
        return conflict("Audio render is active");
    impl_->closed = true;
    impl_->commands.head.store(impl_->commands.tail.load(std::memory_order_relaxed),
                               std::memory_order_relaxed);
    impl_->voices = {};
    for (auto& slot : impl_->slots)
        slot.buffer.reset();
    impl_->rendering.clear(std::memory_order_release);
    return {};
}

AudioRenderStatus AudioMixer::render(std::span<float> output) noexcept {
    if (output.empty() || output.size() % channels ||
        output.size() > audio_mixer_maximum_frames * channels)
        return AudioRenderStatus::invalid_block;
    std::fill(output.begin(), output.end(), 0.F);
    if (impl_->rendering.test_and_set(std::memory_order_acquire))
        return AudioRenderStatus::busy;
    const auto result = impl_->closed ? AudioRenderStatus::closed : impl_->mix(output);
    impl_->rendering.clear(std::memory_order_release);
    return result;
}
} // namespace shark::client
