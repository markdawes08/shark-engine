#pragma once

#include "shark/character_appearance.hpp"
#include "shark/tools/asset_import.hpp"

namespace shark::tools {

enum class CharacterDetail { full, standard, reduced };

// One immutable authoring observation. Owns all required mesh leases, including
// the original (coarse) rig when the optional fan refinement is requested.
struct CharacterPresentation {
    std::shared_ptr<const CharacterAnimation> rig;
    std::shared_ptr<const CharacterAnimation> coarse;
    CharacterAppearance appearance;
    std::optional<CharacterPlayback> playback;
    math::Mat4 actor_to_scene;
    CharacterDetail detail;
};

struct AuthoringCharacter {
    AssetCacheKey key;
    CharacterPresentation presentation;
};

[[nodiscard]] Result<CharacterAsset> refine_character_mesh(const CharacterAsset& source);
// Settings are the character importer's validated settings, never runtime input.
[[nodiscard]] Result<CharacterPresentation>
prepare_character_presentation(const CharacterAsset& source, std::string_view settings_json);

} // namespace shark::tools
