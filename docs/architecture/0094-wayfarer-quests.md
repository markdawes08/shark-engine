# ADR 0094. Wayfarer quest credit and rewards

Accepted 2026-12-26 for [M07e](../roadmap/reference-game-plan.md).

## Decision

Give explicitly registered regional NPCs combat lives. Keep them under the
existing [combat](0061-authoritative-combat.md) and native lifecycle owners.
Only the regional owner exposes the last successful tick's interactions and
lethal strikes. Combat outcomes sent to a client have no reward authority.

Wayfarer connects those observations to [authored quests](0090-wayfarer-catalog.md).
Capture the change immediately, then assign its inventory operation after
prior work settles. This lets a strike resolve while the worker is busy.
The grant follows the rule accepted by that character. A later catalog edit
cannot change an earned reward.

Keep [quest progress](../wayfarer-quests.md) with the character's
[inventory](0092-wayfarer-inventory.md). Separate the final defeat from
the claim so capacity failure cannot erase progress. Persist the claim flag
and the item changes together. The flag remains after the bounded retry
history expires. The initial profile credits only the lethal attacker and
allows each quest once per character.

## Compatibility

Store schema 5 and its 3,072-byte row limit remain in place. Inventory
payload v3 uses binary UUIDs, a base checkpoint, eight or fewer receipts
and a digest of the expected final inventory. Replay reconstructs the
historical results. The full payload retains its own checksum. The worst
case needs 2,718 bytes. Existing v1 and v2 rows remain readable. Older
servers cannot read v3 rows, so keep a verified backup before using quests.

Co-located cut v6 includes NPC lifecycle and event records, quest requests
and results. The portable child image has no Wayfarer inventory owner and
remains unchanged. The catalog, player combat wire and passive NPC defaults
remain compatible.
