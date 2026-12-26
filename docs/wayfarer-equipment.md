# Wayfarer equipment

A character can wear one weapon and one piece of armor. Both remain in their
original [bag](wayfarer-inventory.md) slots. A full bag still permits swapping
or removing gear. Equipping a different stack in a worn slot replaces the old
reference in one operation. No stack moves, splits or disappears.

## Server commands

After [world entry](wayfarer-entry.md), use the original inventory owner and
the [server adapter](../games/wayfarer/server/include/shark/wayfarer/equipment_server.hpp).

1. Inspect the current bag. For equip, call `prepare_equip` with the server's
   [catalog](wayfarer-catalog.md), the confirmed inventory snapshot and the
   player's `EquipIntent`. The intent carries only the next inventory sequence,
   expected revision and stack ID. Preparation checks the observation and
   resolves the definition, slot and power. Never accept a player-supplied
   inventory, catalog, prepared request or modifier.
2. For removal use `prepare_bag_intent` with `UnequipStack{stack, slot}`.
   This requires the exact current reference and works after a definition is
   retired. A catalog edit does not change an already equipped item's power.
3. Retain the prepared request, submit through `RegionWorld::submit_inventory`
   and take the ticket through `take_inventory`. Follow the same session,
   writer and [retry rules](wayfarer-inventory.md#admission-and-retries) as
   other operations. Reuse the original resolved power on an uncertain retry.

Preparation failures spend no sequence. The store rechecks revision, owner,
writer and actual stack. Only a stack with quantity and limit both equal to
one can be worn. Re-equipping a worn stack rejects. The same definition cannot
occupy both slots. A failed business check retains its rejection in the same
eight-operation window. Only a committed mutation advances the bag revision.

## Combat

Use `CombatRules::create(snow_pass_combat())` for the persistent regional
world. The owner reads each character's weapon and armor power from
`CharacterAuthority::equipment` before native work. It uses the last drained
committed result, including a commit whose original session disconnected.
A submitted command, failed operation or historical replay cannot change it.
The worker restores this state when opening or recovering the store.
No database query runs in the tick.

The [server Lua rule](authoritative-combat.md#server-lua-rules) calculates
strike and projectile damage as `clamp(10 + attack - defense, 1, 25)`.
Attack is the attacker's weapon power and defense is the target's armor
power. An empty slot contributes zero. An iron axe (6) striking a snowhide
coat (3) deals 13 before the remaining health cap. A projectile keeps its
launch decision. Interactions deal zero damage. Attack and interaction
cooldowns remain 10 and 5 ticks respectively.

## Replication and appearance

Call `publish_equipment` on the server for each newly visible player life,
on a gear change and when resynchronizing. Skip NPCs, which have no inventory
writer. Send the current combat baseline first.
Every call rechecks the actual recipient connection and regional grant. Only
the observer and targets in that recipient's current combat view are eligible.
A successful call queues one full snapshot. If the transport is full, publish
the current view again when ready. A send failure cannot undo a commit.

The [equipment protocol](../games/wayfarer/include/shark/wayfarer/equipment.hpp)
uses [message kind 15](network-transport.md) from an authenticated server.
Each field is big endian. The 68-byte prefix is ASCII `WE`, version 1,
a one-byte presence mask, recipient session UUID, u64 ownership epoch,
recipient combat stream UUID, target life UUID and u64 visual revision.
Bit 0 adds the weapon definition UUID and bit 1 adds the armor definition
UUID, in that order. Each UUID occupies 16 bytes. Other bits, versions,
trailing data and invalid identities reject. No stack, bag, account, writer,
power, asset path or transform is sent.

The visual revision starts at one. It advances only when the visible
definition in either slot changes. Switching to another copy of the same
item can change server power without revealing a private bag operation.

On the client, decode the frame with `decode_equipment_view`. Create one
`EquipmentClient` per visible life from the current accepted combat state
and a [CharacterAppearance](character-appearance.md) for the exact rig.
Supply local `EquipmentVisual` mappings from definition ID and slot to
prepared rigid attachments. Call `apply` with the latest accepted combat
state, view, animator, prepared assets, mappings and current local appearance
revision. Use `appearance()` for rendering. A newer full view can skip
revisions. An exact duplicate does no work. Stale or conflicting views and
missing, invalid or ambiguous attachments preserve the last valid appearance.
Replacement owns the complete equipment set and retains body tint. Discard
the binding when visibility ends, or the recipient session, stream or life
changes. The client owns no gameplay modifiers.

## Compatibility

The database remains at schema 5. Existing inventory payloads (v1) read as
unequipped. Payload v2 adds the visual revision and both stack references
with power to each bag, plus equip and unequip requests to the history.
The store writes v2 for equipment history without [quest data](wayfarer-quests.md).
Earlier binaries reject v2 rows. Keep a verified backup before enabling
equipment. All rows retain
the existing checksum, validation and 3,072-byte limit.

Co-located [cut encoding](gameplay-transfer-cuts.md) v5 and later include the current
gear, requests and outcomes. The portable child image and the existing
inventory, combat and entry commands retain their roles. Use matching peers
for visual messages. M07i owns the player-facing equipment controls.
