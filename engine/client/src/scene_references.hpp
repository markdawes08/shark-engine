#pragma once

#include <shark/scene.hpp>

namespace shark::client::detail {
enum class SceneInput { loose, package };

// Check every page before device creation or installation of an F5 replacement.
// Editor previews can still load these values through LoadedPreparedScene.
inline Result<void> validate_runtime_components(const Scene& scene, SceneInput input) {
    auto stats = scene.stats();
    if (!stats)
        return stats.error();
    const bool loose = input == SceneInput::loose;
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
            return Error{ErrorCode::capability_unavailable,
                         "Runtime does not yet support prepared audio scenes or clip dependencies",
                         std::move(context)};
        }
        if (!page.value().next_cursor())
            return {};
        const auto cursor = *page.value().next_cursor();
        page = scene.continue_query(cursor);
    }
    return std::move(page).error();
}
} // namespace shark::client::detail
