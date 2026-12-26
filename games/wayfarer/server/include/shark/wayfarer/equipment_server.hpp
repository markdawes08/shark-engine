#pragma once

#include "shark/server/regions.hpp"
#include "shark/wayfarer/equipment.hpp"

namespace shark::wayfarer {

// A player chooses a stack. Resolve the definition and power on the server
// from the player's confirmed inventory and the current trusted catalog.
struct EquipIntent {
    std::uint64_t sequence;
    std::uint64_t expected_revision;
    std::uint64_t stack;
};

[[nodiscard]] Result<storage::InventoryRequest>
prepare_equip(const Catalog& catalog, const storage::Inventory& inventory, EquipIntent intent);

// Use with CombatRules::create in a persistent RegionWorld. The host supplies
// the actual committed attack and defense observations on every evaluation.
[[nodiscard]] ScriptSourceSnapshot snow_pass_combat();

// One complete visual snapshot for the recipient's own or a visible target
// life. Send on entry, visibility changes, equipment changes or resync.
// Success means queued on this authenticated connection.
[[nodiscard]] Result<void> publish_equipment(server::RegionWorld& world,
                                             storage::CharacterAuthority& authority,
                                             const server::RegionGrant& observer,
                                             net::TlsTransport& transport,
                                             net::CombatTargetId target, MonotonicTime now);

} // namespace shark::wayfarer
