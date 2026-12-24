#pragma once

#include "shark/character_animation.hpp"

namespace shark::client {

// The source owns playback, palettes and socket bindings. The reduced asset
// supplies only compatible geometry and its associated vertex influences.
class CharacterLodMesh final {
  public:
    [[nodiscard]] static Result<std::shared_ptr<const CharacterLodMesh>>
    create(std::shared_ptr<const CharacterAnimation> source,
           std::shared_ptr<const CharacterAnimation> reduced);
    CharacterLodMesh(const CharacterLodMesh&) = delete;
    CharacterLodMesh& operator=(const CharacterLodMesh&) = delete;

    [[nodiscard]] const CharacterAnimation& source() const noexcept;
    [[nodiscard]] const CharacterAnimation& reduced() const noexcept;

  private:
    CharacterLodMesh(std::shared_ptr<const CharacterAnimation> source,
                     std::shared_ptr<const CharacterAnimation> reduced);

    std::shared_ptr<const CharacterAnimation> source_;
    std::shared_ptr<const CharacterAnimation> reduced_;
};

} // namespace shark::client
