#include "shark/wayfarer/catalog.hpp"

#include <algorithm>
#include <set>
#include <string>
#include <utility>

namespace shark::wayfarer {
namespace {

Error invalid(std::string path, std::string message) {
    return {ErrorCode::invalid_configuration,
            std::move(message),
            {.operation = "wayfarer.validate", .path = std::move(path)}};
}

Result<void> validate_definition(std::set<StableId>& ids, const StableId& id, const Name& name,
                                 const std::string& path) {
    if (!ids.insert(id).second) {
        return invalid(path + "/id", "item and quest IDs must be unique across the catalog");
    }
    if (name.value.size() > maximum_name_bytes ||
        name.value.find_first_not_of(' ') == std::string::npos) {
        return invalid(path + "/name",
                       "name must contain 1..64 UTF-8 bytes and cannot be all spaces");
    }
    if (auto result = validate_name(name); !result) {
        return invalid(path + "/name", result.error().message);
    }
    return {};
}

} // namespace

Result<void> validate_definitions(const Catalog& catalog) {
    if (catalog.items.size() > maximum_items) {
        return invalid("/items", "catalog exceeds 32 items");
    }
    if (catalog.quests.size() > maximum_quests) {
        return invalid("/quests", "catalog exceeds 16 quests");
    }

    std::set<StableId> ids;
    for (std::size_t i = 0; i < catalog.items.size(); ++i) {
        const auto& item = catalog.items[i];
        const auto path = "/items/" + std::to_string(i);
        if (auto result = validate_definition(ids, item.id.value(), item.name, path); !result) {
            return result;
        }
        if (item.slot != Slot::none && item.slot != Slot::weapon && item.slot != Slot::armor) {
            return invalid(path + "/slot", "slot must be none, weapon or armor");
        }
        if (item.stack_limit == 0 || item.stack_limit > maximum_stack) {
            return invalid(path + "/stack_limit", "stack limit must be in 1..999");
        }
        if (item.slot != Slot::none && item.stack_limit != 1) {
            return invalid(path + "/stack_limit", "equipment must have a stack limit of one");
        }
        if (item.power > maximum_power || (item.slot == Slot::none && item.power != 0)) {
            return invalid(path + "/power",
                           "power must be in 0..100 for equipment and zero otherwise");
        }
    }

    for (std::size_t i = 0; i < catalog.quests.size(); ++i) {
        const auto& quest = catalog.quests[i];
        const auto path = "/quests/" + std::to_string(i);
        if (auto result = validate_definition(ids, quest.id.value(), quest.name, path); !result) {
            return result;
        }
        if (quest.target == quest.giver) {
            return invalid(path + "/target",
                           "quest target must reference a different authored NPC");
        }
        if (quest.count == 0 || quest.count > maximum_defeats) {
            return invalid(path + "/count", "required defeats must be in 1..100");
        }
        const auto reward = std::ranges::find(catalog.items, quest.reward_item, &Item::id);
        if (reward == catalog.items.end()) {
            return invalid(path + "/reward_item", "quest reward must reference a catalog item");
        }
        if (quest.reward_count == 0 || quest.reward_count > reward->stack_limit) {
            return invalid(path + "/reward_count", "reward must fit in one nonempty stack");
        }
    }
    return {};
}

Result<void> validate(const Catalog& catalog, std::span<const AuthoredEntityId> npcs) {
    if (auto result = validate_definitions(catalog); !result)
        return result;
    for (std::size_t i = 0; i < catalog.quests.size(); ++i) {
        const auto& quest = catalog.quests[i];
        const auto path = "/quests/" + std::to_string(i);
        if (std::ranges::find(npcs, quest.giver) == npcs.end())
            return invalid(path + "/giver", "quest giver must reference an authored NPC");
        if (std::ranges::find(npcs, quest.target) == npcs.end())
            return invalid(path + "/target", "quest target must reference an authored NPC");
    }
    return {};
}

} // namespace shark::wayfarer
