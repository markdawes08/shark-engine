#include "shark/wayfarer/quests.hpp"

#include <algorithm>

namespace shark::wayfarer {
namespace {
static_assert(maximum_quests == storage::maximum_quests);
static_assert(maximum_defeats == storage::maximum_defeats);

Error conflict(const char* operation, const char* message) {
    return {ErrorCode::conflict, message, {.operation = operation}};
}

Result<net::CombatTargetId> observe(const server::RegionWorld& world,
                                    const server::RegionGrant& player,
                                    const storage::Inventory& inventory, WorldEntityId subject,
                                    CombatActionKind kind, const char* operation) {
    const auto writer = world.current_writer(player);
    if (!writer)
        return writer.error();
    if (writer.value().store != inventory.owner.store ||
        writer.value().character != inventory.owner.character)
        return conflict(operation, "Quest inventory belongs to another writer");

    const auto events = world.npc_events();
    if (!events)
        return events.error();
    const auto event = std::ranges::find_if(events.value(), [&](const server::NpcEvent& row) {
        return row.kind == kind && row.npc == subject && row.character == writer.value().character;
    });
    if (event == events.value().end())
        return conflict(operation, "No matching NPC outcome on the last committed tick");
    return event->life;
}

} // namespace

Result<storage::InventoryRequest> QuestChange::prepare(const storage::Inventory& settled) {
    constexpr auto operation = "wayfarer.quest.prepare";
    if (settled.owner != request_.owner)
        return conflict(operation, "Quest event belongs to another character");
    if (request_.sequence)
        return request_;
    if (settled.high_watermark < observed_ || settled.revision < request_.expected_revision)
        return conflict(operation, "Quest event requires a current inventory observation");
    auto request = request_;
    request.sequence = settled.high_watermark + 1;
    request.expected_revision = settled.revision;
    if (auto valid = storage::validate_inventory_request(request); !valid)
        return valid.error();
    request_ = request;
    return request_;
}

Result<QuestChange> QuestChange::accept(const server::RegionWorld& world,
                                        const server::RegionGrant& player,
                                        const storage::Inventory& inventory, QuestId quest,
                                        const Catalog& catalog,
                                        std::span<const QuestNpc> bindings) {
    constexpr auto operation = "wayfarer.quest.accept";
    if (auto valid = validate_definitions(catalog); !valid)
        return valid.error();
    const auto rule = std::ranges::find(catalog.quests, quest, &Quest::id);
    if (rule == catalog.quests.end())
        return conflict(operation, "Unknown quest definition");

    if (bindings.size() > server::region_world_maximum_npcs)
        return conflict(operation, "Too many NPC bindings");
    for (const auto& binding : bindings) {
        if (std::ranges::count(bindings, binding.authored, &QuestNpc::authored) != 1 ||
            std::ranges::count(bindings, binding.entity, &QuestNpc::entity) != 1)
            return conflict(operation, "Ambiguous quest NPC binding");
    }
    const auto giver = std::ranges::find(bindings, rule->giver, &QuestNpc::authored);
    const auto target = std::ranges::find(bindings, rule->target, &QuestNpc::authored);
    if (giver == bindings.end() || target == bindings.end())
        return conflict(operation, "Quest requires both authored NPC bindings");

    const auto npcs = world.npcs();
    if (!npcs)
        return npcs.error();
    const auto enemy = std::ranges::find_if(npcs.value(), [&](const server::RegionNpcActor& row) {
        return row.grant.entity == target->entity && row.role == server::NpcRole::enemy;
    });
    if (enemy == npcs.value().end())
        return conflict(operation, "Quest target requires a registered enemy");
    // Only a giver can produce a successful interaction event.
    if (auto interaction =
            observe(world, player, inventory, giver->entity, CombatActionKind::interact, operation);
        !interaction)
        return interaction.error();

    const auto item = std::ranges::find(catalog.items, rule->reward_item, &Item::id);
    return QuestChange{inventory, storage::StartQuest{storage::QuestDefinitionId{quest.value()},
                                                      giver->entity,
                                                      target->entity,
                                                      rule->count,
                                                      {storage::ItemDefinitionId{item->id.value()},
                                                       rule->reward_count, item->stack_limit}}};
}

Result<QuestChange> QuestChange::credit(const server::RegionWorld& world,
                                        const server::RegionGrant& player,
                                        const storage::Inventory& inventory, QuestId quest) {
    constexpr auto operation = "wayfarer.quest.credit";
    const storage::QuestDefinitionId id{quest.value()};
    const auto row = std::ranges::find_if(
        inventory.quests, [&](const auto& progress) { return progress.rule.quest == id; });
    if (row == inventory.quests.end() || row->defeats >= row->rule.required)
        return conflict(operation, "Quest has no outstanding defeats");
    const auto life =
        observe(world, player, inventory, row->rule.target, CombatActionKind::strike, operation);
    if (!life)
        return life.error();
    if (row->last_life == life.value())
        return conflict(operation, "This enemy life has already been credited");
    return QuestChange{inventory,
                       storage::CreditDefeat{id, row->rule.target, life.value(), row->defeats}};
}
} // namespace shark::wayfarer
