# ADR 0093. Wayfarer equipment

Accepted 2026-12-26 for [M07d](../roadmap/reference-game-plan.md).

## Decision

Keep one weapon and one armor reference in the [inventory ledger](0092-wayfarer-inventory.md).
Each reference points at an owned singleton stack and records its power at
equip time. Wearing gear reserves its original bag slot. Removing gear from
a full bag always has room. An equip request resolves the observed item on
the trusted server and the store checks that same definition, stack and bag
revision when committing. Unequip requires the current stack and slot.

Cache only the equipped items, power and visual revision on the character
owner at startup and when it drains a committed result. Apply every fresh
commit even when delivery to the old player is fenced. A replay can return an
older snapshot, so it cannot update this cache. Take one writer-checked set
before native work. Give the [combat rule](0061-authoritative-combat.md) the
attacker's weapon power and the target's armor power. Keep the damage formula
and catalog in Wayfarer. Retain the launch decision for a projectile.

The observer receives two optional item IDs in one complete message bound
to the existing session, combat stream and visible target life. A visual
revision avoids exposing unrelated inventory activity. Local mappings and
[CharacterAppearance](0073-character-appearance.md) own attachment assets,
transforms and tint. A missing mapping cannot affect server gameplay.

## Compatibility

The [equipment contract](../wayfarer-equipment.md) specifies schema 5
inventory payloads v1 and v2, co-located cuts v5 and authenticated server
message kind 15. Older peers reject the new message and earlier servers
reject v2 inventory rows. No source catalog migration is needed. The
portable child profile has no inventory service and keeps its existing
image. Player equipment controls remain in M07i.
