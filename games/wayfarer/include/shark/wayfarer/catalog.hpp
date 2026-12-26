#pragma once

#include "shark/name.hpp"
#include "shark/scene_identity.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace shark::wayfarer {

inline constexpr std::size_t maximum_items = 32;
inline constexpr std::size_t maximum_quests = 16;
inline constexpr std::size_t maximum_name_bytes = 64;
inline constexpr std::uint32_t maximum_stack = 999;
inline constexpr std::uint32_t maximum_power = 100;
inline constexpr std::uint32_t maximum_defeats = 100;

using ItemId = TypedId<struct ItemIdDomain>;
using QuestId = TypedId<struct QuestIdDomain>;

enum class Slot { none, weapon, armor };

struct Item {
    ItemId id;
    Name name;
    std::uint32_t stack_limit{1};
    Slot slot{Slot::none};
    std::uint32_t power{0};
    bool operator==(const Item&) const = default;
};

struct Quest {
    QuestId id;
    Name name;
    AuthoredEntityId giver;
    AuthoredEntityId target;
    std::uint32_t count;
    ItemId reward_item;
    std::uint32_t reward_count;
    bool operator==(const Quest&) const = default;
};

struct Catalog {
    std::vector<Item> items;
    std::vector<Quest> quests;
    bool operator==(const Catalog&) const = default;
};

// An existing file may need repair after an NPC disappears from the scene.
[[nodiscard]] Result<void> validate_definitions(const Catalog& catalog);

// The caller supplies the NPC identities from the same authored world snapshot.
// Validation checks definitions only and grants no live items or quest progress.
[[nodiscard]] Result<void> validate(const Catalog& catalog, std::span<const AuthoredEntityId> npcs);

} // namespace shark::wayfarer
