#pragma once

#include <shark/client/audio_mixer.hpp>
#include <shark/prepared_startup.hpp>

#include <algorithm>
#include <set>

namespace shark::client::detail {
enum class SceneInput { loose, package };

// Check every page before device creation or installation of an F5 replacement.
// Editor previews can still load these values through LoadedPreparedScene.
inline Result<void>
validate_runtime_components(const Scene& scene, SceneInput input,
                            const std::vector<PreparedStartupAudio>* audio = nullptr) {
    auto stats = scene.stats();
    if (!stats)
        return stats.error();
    const bool loose = input == SceneInput::loose;
    bool has_audio = false;
    std::size_t listeners{}, sources{};
    std::set<AssetId> referenced;
    SceneQueryOptions options;
    options.fields = {.name = false,
                      .transform = false,
                      .hierarchy = false,
                      .script = loose,
                      .audio_source = true,
                      .audio_listener = true};
    options.expected_revision = SceneRevision{stats.value().instance, stats.value().revision};
    auto page = scene.query_entities(options);
    while (page) {
        for (const auto& entity : page.value().entities()) {
            if (!entity.script && !entity.audio_source && !entity.audio_listener)
                continue;
            ErrorContext context{.operation = loose ? "client.scene.run" : "client.package.load"};
            if (const auto* authored = std::get_if<AuthoredEntityId>(&entity.reference.identity))
                context.entity_id = authored->value().to_string();
            if (entity.script) {
                context.path = entity.script->source;
                return Error{ErrorCode::capability_unavailable,
                             "Script components require a validated client package",
                             std::move(context)};
            }
            if (entity.audio_source)
                context.asset_id = entity.audio_source->clip.value().to_string();
            if (loose || !audio)
                return Error{ErrorCode::capability_unavailable,
                             "Audio components require a validated v3 client package",
                             std::move(context)};
            has_audio = true;
            if (entity.audio_listener && entity.audio_listener->enabled && ++listeners > 1)
                return Error{ErrorCode::invalid_configuration, "Multiple enabled audio listeners",
                             std::move(context)};
            if (entity.audio_source) {
                const auto& source = *entity.audio_source;
                if (source.enabled && ++sources > audio_mixer_maximum_voices)
                    return Error{ErrorCode::invalid_configuration, "Too many enabled audio sources",
                                 std::move(context)};
                if (std::none_of(audio->begin(), audio->end(),
                                 [&](const auto& clip) { return clip.asset == source.clip; }))
                    return Error{ErrorCode::invalid_configuration, "Missing packaged audio source",
                                 std::move(context)};
                referenced.insert(source.clip);
            }
        }
        if (!page.value().next_cursor()) {
            if (audio && (!has_audio || referenced.size() != audio->size()))
                return Error{ErrorCode::invalid_configuration,
                             "Unexpected audio inventory for the prepared scene",
                             {.operation = "client.package.load"}};
            return {};
        }
        const auto cursor = *page.value().next_cursor();
        page = scene.continue_query(cursor);
    }
    return std::move(page).error();
}
} // namespace shark::client::detail
