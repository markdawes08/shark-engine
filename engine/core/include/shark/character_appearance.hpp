#pragma once

#include "shark/character_animation.hpp"

namespace shark {

inline constexpr std::size_t character_maximum_sockets = 32;
using CharacterTint = std::array<float, 4>;
inline constexpr CharacterTint character_neutral_tint{1, 1, 1, 1};

struct CharacterSocket {
    std::uint32_t id;
    // Authored glTF node index, resolved once against this rig snapshot.
    std::uint32_t source_node;
    Transform local{};
};

struct CharacterEquipment {
    std::uint32_t socket;
    AssetId asset;
    std::uint32_t mesh_index{};
    Transform local{};
    CharacterTint tint{character_neutral_tint};
};

struct CharacterAttachmentPose {
    std::uint32_t socket;
    std::shared_ptr<const PreparedMeshAsset> asset;
    std::uint32_t mesh_index;
    math::Mat4 item_to_asset;
    CharacterTint tint;
};

// A visual state value on the animator's serialized caller. Each evaluation
// reads that rig's current displayed pose and owns its returned mesh leases.
class CharacterAppearance final {
  public:
    [[nodiscard]] static Result<CharacterAppearance>
    create(std::shared_ptr<const CharacterAnimation> animation,
           std::span<const CharacterSocket> sockets);
    CharacterAppearance(CharacterAppearance&&) noexcept = default;
    CharacterAppearance& operator=(CharacterAppearance&&) noexcept = default;

    [[nodiscard]] std::uint64_t revision() const noexcept;
    [[nodiscard]] CharacterTint tint() const noexcept;
    [[nodiscard]] Result<math::Mat4> socket_pose(const CharacterAnimator& animator,
                                                 std::uint32_t socket) const;
    [[nodiscard]] Result<std::vector<CharacterAttachmentPose>>
    evaluate(const CharacterAnimator& animator) const;

    // Replace the complete visual set at the expected revision. Validate the
    // candidate against the displayed pose before publishing any change.
    [[nodiscard]] Result<void> replace(const CharacterAnimator& animator,
                                       const PreparedAssets& assets,
                                       std::span<const CharacterEquipment> equipment,
                                       CharacterTint tint, std::uint64_t expected_revision);

  private:
    struct Socket {
        std::uint32_t id;
        std::uint32_t node;
        math::Mat4 local;
    };
    struct Item {
        std::size_t socket_index;
        std::shared_ptr<const PreparedMeshAsset> asset;
        std::uint32_t mesh_index;
        math::Mat4 local;
        CharacterTint tint;
    };

    explicit CharacterAppearance(std::shared_ptr<const CharacterAnimation> animation);
    [[nodiscard]] Result<void> check_animator(const CharacterAnimator& animator,
                                              const char* operation) const;
    [[nodiscard]] Result<math::Mat4> compose_socket(const CharacterPose& pose, const Socket& socket,
                                                    const char* operation) const;
    [[nodiscard]] Result<math::Mat4> compose_item(const CharacterPose& pose, const Item& item,
                                                  const char* operation) const;
    [[nodiscard]] std::vector<Socket>::const_iterator find_socket(std::uint32_t id) const;

    std::shared_ptr<const CharacterAnimation> animation_;
    std::vector<Socket> sockets_;
    std::vector<Item> equipment_;
    CharacterTint tint_{character_neutral_tint};
    std::uint64_t revision_{1};
};

} // namespace shark
