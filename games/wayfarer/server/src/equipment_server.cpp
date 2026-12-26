#include "shark/wayfarer/equipment_server.hpp"

#include <algorithm>

namespace shark::wayfarer {
static_assert(maximum_power == storage::maximum_equipment_power);

Result<storage::InventoryRequest>
prepare_equip(const Catalog& catalog, const storage::Inventory& inventory, EquipIntent intent) {
    constexpr auto operation = "wayfarer.inventory.equip";
    if (auto valid = validate_definitions(catalog); !valid)
        return valid.error();
    if (inventory.stacks.size() > storage::inventory_slots ||
        intent.expected_revision != inventory.revision)
        return Error{ErrorCode::conflict, "Equip requires the observed bag revision", {operation}};
    const auto stack = std::ranges::find(inventory.stacks, intent.stack, &storage::ItemStack::id);
    if (stack == inventory.stacks.end() || stack->count != 1 || stack->limit != 1)
        return Error{ErrorCode::invalid_argument, "Equip requires an owned singleton", {operation}};
    const auto item = std::ranges::find(catalog.items, ItemId{stack->item.value()}, &Item::id);
    if (item == catalog.items.end() || item->slot == Slot::none)
        return Error{ErrorCode::invalid_argument, "Item is not wearable", {operation}};

    const auto slot =
        item->slot == Slot::weapon ? storage::EquipmentSlot::weapon : storage::EquipmentSlot::armor;
    storage::InventoryRequest request{
        inventory.owner, intent.sequence, intent.expected_revision,
        storage::EquipStack{intent.stack, stack->item, slot, item->power}};
    if (auto valid = storage::validate_inventory_request(request); !valid)
        return valid.error();
    return request;
}

ScriptSourceSnapshot snow_pass_combat() {
    return {"wayfarer/snow_pass.lua", R"lua(
        function on_combat(kind, tick, actor, target, distance, state, attack, defense)
            if kind == 2 then return true, 0, 5 end
            local damage = math.max(1, math.min(25, 10 + attack - defense))
            return true, damage, 10
        end
    )lua"};
}

Result<void> publish_equipment(server::RegionWorld& world, storage::CharacterAuthority& authority,
                               const server::RegionGrant& observer, net::TlsTransport& transport,
                               net::CombatTargetId target, MonotonicTime now) {
    constexpr auto operation = "wayfarer.equipment.publish";
    const auto current = world.view(observer, authority, transport, now);
    if (!current)
        return current.error();
    const auto& state = current.value();
    if (target != state.self &&
        std::ranges::find(state.targets, target, &net::CombatTargetState::id) ==
            state.targets.end())
        return Error{
            ErrorCode::conflict, "Equipment target is outside the current view", {operation}};

    const auto actors = world.actors();
    if (!actors)
        return actors.error();
    const auto actor = std::ranges::find(actors.value(), target, &server::RegionActor::target);
    if (actor == actors.value().end())
        return Error{ErrorCode::conflict, "Equipment target has expired", {operation}};
    const auto writer = world.current_writer(actor->grant);
    if (!writer)
        return writer.error();
    const auto gear = authority.equipment(writer.value());
    if (!gear)
        return gear.error();
    EquipmentView view{state.session, state.ownership_epoch, state.stream, target,
                       gear.value().revision};
    if (gear.value().weapon)
        view.weapon = ItemId{gear.value().weapon->item.value()};
    if (gear.value().armor)
        view.armor = ItemId{gear.value().armor->item.value()};
    auto bytes = encode_equipment_view(view);
    if (!bytes)
        return bytes.error();
    return transport.send(net::MessageKind::equipment_view, bytes.value());
}
} // namespace shark::wayfarer
