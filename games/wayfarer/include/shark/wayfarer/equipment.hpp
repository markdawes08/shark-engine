#pragma once

#include "shark/character_appearance.hpp"
#include "shark/net/combat.hpp"
#include "shark/wayfarer/catalog.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace shark::wayfarer {

// The first three fields bind this observation to the recipient. The target
// identifies one visible life. Only the public item choices cross the wire.
struct EquipmentView {
    net::SessionId session;
    std::uint64_t ownership_epoch;
    net::CombatStreamId stream;
    net::CombatTargetId target;
    std::uint64_t revision;
    std::optional<ItemId> weapon{};
    std::optional<ItemId> armor{};
    bool operator==(const EquipmentView&) const = default;
};

// WE, u8 version, u8 presence bits (weapon 1, armor 2), then fields in
// declaration order. IDs occupy 16 bytes and integers are big endian.
inline constexpr std::uint8_t equipment_protocol_version = 1;
inline constexpr std::size_t equipment_maximum_bytes = 100;
[[nodiscard]] Result<std::vector<std::byte>> encode_equipment_view(const EquipmentView& view);
[[nodiscard]] Result<EquipmentView> decode_equipment_view(std::span<const std::byte> bytes);

// The client maps each catalog ID to one slot and a local prepared attachment.
struct EquipmentVisual {
    ItemId item;
    Slot slot;
    CharacterEquipment attachment;
};
enum class EquipmentUpdate { applied, duplicate };

// One owner per visible life, used on the animator's serialized caller. Supply
// the latest accepted CombatClient state and only views from its verified peer.
// A new session, stream or life requires a fresh binding.
class EquipmentClient final {
  public:
    [[nodiscard]] static Result<EquipmentClient> create(const net::CombatState& state,
                                                        net::CombatTargetId target,
                                                        CharacterAppearance appearance);
    [[nodiscard]] const CharacterAppearance& appearance() const noexcept {
        return appearance_;
    }
    [[nodiscard]] Result<EquipmentUpdate>
    apply(const net::CombatState& state, const EquipmentView& view,
          const CharacterAnimator& animator, const PreparedAssets& assets,
          std::span<const EquipmentVisual> visuals, std::uint64_t expected_appearance_revision);

  private:
    EquipmentClient(const net::CombatState& state, net::CombatTargetId target,
                    CharacterAppearance appearance);
    CharacterAppearance appearance_;
    net::CombatTargetId self_;
    std::uint64_t tick_;
    EquipmentView last_;
};

} // namespace shark::wayfarer
