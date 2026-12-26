#include "shark/client/offline_audio.hpp"
#include "shark/client/scene_audio.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace shark::client {
namespace {
constexpr auto block_frames = audio_mixer_sample_rate / 60;
static_assert(block_frames * 60 == audio_mixer_sample_rate &&
              block_frames <= audio_mixer_maximum_frames);
} // namespace

class OfflineAudio {
  public:
    PlayAudioOutput* output{};
    bool submitted{};
    ~OfflineAudio() {
        // A rejected replacement may briefly share the active host. Only the
        // session that actually submitted samples owns its output lifetime.
        if (submitted)
            output->reset();
    }

    RenderOrigin origin;
    std::vector<SceneAudioClip> clips;
    std::unique_ptr<SceneAudio> player;
    std::shared_ptr<PlayAudioStats> observation = std::make_shared<PlayAudioStats>();

    Result<void> publish(const Scene& scene, std::span<const PlayAudioCommand> commands,
                         bool advance) {
        const auto state = scene.stats();
        if (!state)
            return state.error();
        const SceneRevision revision{state.value().instance, state.value().revision};
        if (auto result = player->submit(scene, revision, clips, origin, {}, commands); !result)
            return result;
        PlayAudioStats next{};
        next.frames = observation->frames;
        next.peak = observation->peak;
        std::array<float, block_frames * audio_mixer_channels> samples;
        if (advance) {
            if (player->render(samples) != AudioRenderStatus::ok)
                return Error{ErrorCode::execution_failed,
                             "Offline audio render failed",
                             {.operation = "audio.play"}};
            next.frames += block_frames;
            next.peak = 0.F;
            for (float sample : samples)
                next.peak = std::max(next.peak, std::abs(sample));
        }
        const auto& frame = player->frame();
        next.listener = frame.listener.has_value();
        next.sources = static_cast<std::uint32_t>(frame.sources.size());
        for (const auto& source : frame.sources) {
            if (source.pending_start)
                ++next.queued;
            if (!source.voice)
                continue;
            const auto status = player->status(*source.voice);
            if (!status)
                return status.error();
            switch (status.value().state) {
            case AudioVoiceState::queued:
                ++next.queued;
                break;
            case AudioVoiceState::playing:
                ++next.playing;
                break;
            case AudioVoiceState::paused:
                ++next.paused;
                break;
            default:
                break;
            }
        }
        *observation = next;
        if (advance && output) {
            submitted = true;
            output->submit(samples);
        }
        return {};
    }
};

Result<ClientSimulation> start_client_simulation(
    std::unique_ptr<LoadedPreparedScene> loaded, std::span<const ScriptSourceSnapshot> scripts,
    std::optional<std::span<const PreparedAudioClip>> audio, PlayAudioOutput* output) {
    try {
        PlayAudioSink sink;
        std::shared_ptr<const PlayAudioStats> observation;
        if (audio) {
            if (!loaded || audio->size() > audio_mixer_maximum_voices)
                return Error{ErrorCode::invalid_argument,
                             "Invalid offline audio inputs",
                             {.operation = "audio.play"}};
            auto playback = std::make_shared<OfflineAudio>();
            playback->output = output;
            playback->origin.world_anchor = loaded->world_origin();
            playback->clips.reserve(audio->size());
            for (const auto& clip : *audio) {
                auto sound = AudioSound::load(clip.payload);
                if (!sound)
                    return std::move(sound).error();
                playback->clips.push_back({clip.asset, std::move(sound).value()});
            }
            auto player = SceneAudio::create();
            if (!player)
                return std::move(player).error();
            playback->player = std::move(player).value();
            observation = playback->observation;
            sink = [playback](const Scene& scene, std::span<const PlayAudioCommand> commands,
                              bool advance) { return playback->publish(scene, commands, advance); };
        }
        auto simulation = OfflineSimulation::start(std::move(loaded), scripts, std::move(sink));
        if (!simulation)
            return std::move(simulation).error();
        return ClientSimulation{std::move(simulation).value(), std::move(observation)};
    } catch (...) {
        return Error{ErrorCode::execution_failed,
                     "Cannot prepare offline audio",
                     {.operation = "audio.play"}};
    }
}
} // namespace shark::client
