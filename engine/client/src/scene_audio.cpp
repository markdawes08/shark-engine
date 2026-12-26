#include "shark/client/scene_audio.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace shark::client {
namespace {
struct Failure {
    Error error;
};
template <typename T> T take(Result<T> result) {
    if (!result)
        throw Failure{std::move(result).error()};
    return std::move(result).value();
}
[[noreturn]] void fail(const char* message, ErrorCode code = ErrorCode::invalid_argument) {
    throw Failure{{code, message, {"audio.scene"}}};
}

void check_origin(const SceneScope& scope, const RenderOrigin& origin,
                  const SceneAudioFrame& previous) {
    const auto& offset = origin.scene_local_offset;
    if (!origin.generation || !std::isfinite(offset.x) || !std::isfinite(offset.y) ||
        !std::isfinite(offset.z))
        fail("Audio origin must be finite with a nonzero generation");
    if (origin.world_anchor)
        take(validate_world_position(*origin.world_anchor));
    if (const auto* replica = std::get_if<ReplicaSceneScope>(&scope)) {
        if (!origin.world_anchor || origin.world_anchor->world != replica->world)
            fail("Replica audio requires an anchor in the same world");
    } else if (!std::holds_alternative<AuthoredSceneScope>(scope)) {
        fail("Server simulation scenes cannot drive client audio",
             ErrorCode::capability_unavailable);
    }
    if (!previous.revision.scene_instance)
        return;
    const auto& old = previous.origin;
    if (origin.generation < old.generation ||
        (origin.generation == old.generation && origin != old))
        fail("Audio origin generation is stale", ErrorCode::conflict);
    if (origin.world_anchor.has_value() != old.world_anchor.has_value() ||
        (origin.world_anchor && origin.world_anchor->world != old.world_anchor->world))
        fail("Audio scene changed world", ErrorCode::conflict);
}

math::Vec3 position(const SceneInspectedEntity& entity, const RenderOrigin& origin) {
    const math::Vec3 local{entity.transform->world_matrix[3]};
    const auto relative = local - origin.scene_local_offset;
    for (int axis = 0; axis < 3; ++axis)
        if (!std::isfinite(relative[axis]) ||
            std::abs(relative[axis]) > world_local_coordinate_limit)
            fail("Audio position exceeds the local frame");
    if (origin.world_anchor)
        take(translate_world_position(*origin.world_anchor, {local.x, local.y, local.z}));
    return relative;
}

struct Emitter {
    EntityHandle entity;
    AudioSource settings;
    math::Vec3 relative;
};

float gain(const Emitter& emitter, const std::optional<math::Vec3>& listener) noexcept {
    const auto& source = emitter.settings;
    if (!source.spatial)
        return static_cast<float>(source.volume);
    if (!listener)
        return 0.F;
    const auto delta = emitter.relative - *listener;
    const auto distance = std::hypot(delta.x, delta.y, delta.z);
    const auto attenuation = std::clamp(
        (source.max_distance - distance) / (source.max_distance - source.min_distance), 0.0, 1.0);
    return static_cast<float>(source.volume * attenuation);
}

SceneAudioFrame capture(const Scene& scene, SceneRevision expected, const RenderOrigin& origin,
                        std::span<const SceneAudioClip> clips, std::span<const EntityHandle> starts,
                        const SceneAudioFrame& previous) {
    if (previous.revision.scene_instance &&
        expected.scene_instance != previous.revision.scene_instance)
        fail("Audio owner belongs to another scene", ErrorCode::conflict);
    if (clips.size() > audio_mixer_maximum_voices || starts.size() > audio_mixer_maximum_voices)
        fail("Audio binding or start list exceeds the voice limit");
    for (std::size_t i = 0; i < clips.size(); ++i)
        if (!clips[i].sound || std::ranges::any_of(clips.first(i), [&](const auto& clip) {
                return clip.id == clips[i].id;
            }))
            fail("Audio bindings must be unique and non-null");

    SceneQueryOptions options;
    options.fields = {.name = false,
                      .transform = true,
                      .hierarchy = false,
                      .audio_source = true,
                      .audio_listener = true};
    options.expected_revision = expected;
    options.page_size = scene_query_maximum_page_size;
    options.scan_budget = scene_query_maximum_page_size;
    auto page = take(scene.query_entities(options));
    check_origin(page.scope(), origin, previous);
    SceneAudioFrame result{expected, origin};
    std::optional<math::Vec3> listener;
    std::vector<Emitter> emitters;
    std::size_t scanned{};
    for (;;) {
        scanned += page.scanned_slots();
        if (scanned > render_scene_maximum_scanned_slots)
            fail("Audio scene scan exceeds the slot limit");
        for (const auto& row : page.entities()) {
            if (row.audio_listener && row.audio_listener->enabled) {
                if (listener)
                    fail("Only one audio listener may be enabled", ErrorCode::conflict);
                result.listener = row.reference.handle;
                listener = position(row, origin);
            }
            if (!row.audio_source || !row.audio_source->enabled)
                continue;
            if (emitters.size() == audio_mixer_maximum_voices)
                fail("Too many enabled audio sources", ErrorCode::conflict);
            const auto& source = *row.audio_source;
            if (std::none_of(clips.begin(), clips.end(),
                             [&](const auto& clip) { return clip.id == source.clip; })) {
                const auto id =
                    std::visit([](const auto& value) { return value.value().to_string(); },
                               row.reference.identity);
                throw Failure{{ErrorCode::invalid_id,
                               "Unresolved scene audio clip",
                               {.operation = "audio.scene",
                                .entity_id = id,
                                .asset_id = source.clip.value().to_string()}}};
            }
            emitters.push_back({row.reference.handle, source,
                                source.spatial ? position(row, origin) : math::Vec3{0.0}});
        }
        if (!page.next_cursor())
            break;
        page = take(scene.continue_query(*page.next_cursor()));
    }
    result.sources.reserve(emitters.size());
    std::size_t matched{};
    for (const auto& emitter : emitters) {
        const auto& source = emitter.settings;
        const auto old =
            std::find_if(previous.sources.begin(), previous.sources.end(), [&](const auto& value) {
                return value.entity == emitter.entity && value.clip == source.clip;
            });
        const bool attached = old != previous.sources.end();
        const bool start = std::find(starts.begin(), starts.end(), emitter.entity) != starts.end();
        if (start)
            ++matched;
        result.sources.push_back({emitter.entity, source.clip, gain(emitter, listener),
                                  source.looping, source.play_on_start,
                                  attached ? old->voice : std::nullopt,
                                  start || (attached ? old->pending_start : source.play_on_start)});
    }
    if (matched != starts.size())
        fail("Duplicate, stale or disabled audio start", ErrorCode::invalid_id);
    return result;
}
} // namespace

SceneAudio::SceneAudio(std::unique_ptr<AudioMixer> mixer) : mixer_(std::move(mixer)) {}

Result<std::unique_ptr<SceneAudio>> SceneAudio::create() {
    auto mixer = AudioMixer::create();
    if (!mixer)
        return std::move(mixer).error();
    return std::unique_ptr<SceneAudio>{new SceneAudio{std::move(mixer).value()}};
}

Result<void> SceneAudio::update(const Scene& scene, SceneRevision expected,
                                std::span<const SceneAudioClip> clips, const RenderOrigin& origin,
                                std::span<const EntityHandle> starts) {
    try {
        take(mixer_->check_owner());
        auto next = capture(scene, expected, origin, clips, starts, frame_);
        take(mixer_->sync_sources(next.sources, clips));
        frame_ = std::move(next);
        return {};
    } catch (Failure& error) {
        return std::move(error.error);
    } catch (...) {
        return Error{ErrorCode::execution_failed, "Cannot prepare scene audio", {"audio.scene"}};
    }
}
Result<AudioVoiceStatus> SceneAudio::status(AudioVoiceHandle handle) const {
    return mixer_->status(handle);
}
AudioRenderStatus SceneAudio::render(std::span<float> output) noexcept {
    return mixer_->render(output);
}
Result<void> SceneAudio::close() {
    auto result = mixer_->close();
    if (result)
        frame_ = {};
    return result;
}
} // namespace shark::client
