# Wayfarer inventory

[M07c](roadmap/reference-game-plan.md) gives each durable character a private
bag with **16 slots**, numbered 0 through 15. A new or migrated character starts
with an empty bag at revision 1, operation sequence 0 and stack ID watermark 0.
The first terminal mutation creates the inventory row. [Catalog items](wayfarer-catalog.md)
are definitions. Each owned stack has a separate ID scoped to its character,
a definition ID, slot, quantity and the limit used when granted. A stack keeps
its ID until consumed. A later stack in a vacated slot gets a fresh ID.

## Commands

The [Wayfarer server adapter](../games/wayfarer/server/include/shark/wayfarer/inventory.hpp)
prepares a typed [storage request](../server/storage/include/shark/storage/store.hpp).
Use the store, account and character of the authenticated regional actor as
the owner. Players can inspect the bag, split and merge stacks, equip and
remove gear, or claim a completed quest.
Only the trusted server can prepare a grant. Neither the Editor nor SharkAuthor can issue one.

| Action | Rule |
| --- | --- |
| Inspect | Use sequence and expected revision zero. Return the current bag in slot order without creating a row or consuming a durable operation. |
| Grant | Validate the trusted catalog and resolve the item once. Fill partial stacks of that item in slot order, then use the lowest empty slots. The whole grant must fit. |
| Split | Move a positive quantity smaller than the source stack into the specified empty slot. Preserve the source ID and allocate a new ID for the split. |
| Merge | Move the requested positive quantity between distinct matching stacks. The destination must fit the entire amount. A fully consumed source ID retires. |
| [Equip](wayfarer-equipment.md) | Use the server catalog to resolve a singleton stack's slot and power. Replace any prior reference in that slot atomically. |
| Unequip | Clear the matching slot and stack reference. The stack stays in the bag. |
| [Quest acceptance and credit](wayfarer-quests.md) | The host resolves the original objective and reward from a giver interaction. Each qualifying enemy life adds one defeat. |
| Claim | Grant the entire saved reward and mark it claimed in one transaction. Full bags preserve the ready quest. |

A stack holds 1 through its declared limit, at most 999. Equipment has limit 1.
A grant can request up to 15,984 units. Split and merge counts cannot exceed
999. A catalog change that would mix limits for one definition rejects the
grant. Existing stacks retain their recorded limits. A definition change
never rewrites owned items.

For example, granting 12 rations with a limit of 10 fills slots 0 and 1 with
10 and 2. Splitting 3 from stack 1 into slot 4 creates stack 3. Merging those
3 into stack 2 retires stack 3. The bag holds 7 and 5 at revision 4.

## Admission and retries

1. After [world entry](wayfarer-entry.md), prepare a bag intent or an authorized
   grant. Retain the complete request. Call `RegionWorld::submit_inventory`
   with the current grant, actual authority and transport, next session envelope,
   request, deadline and current time. A settled persisted writer is required.
   A successful submission spends one session command and returns a worker ticket.
2. Take the ticket with `RegionWorld::take_inventory`. While pending, keep the
   ticket and continue simulation. Check delivery, the owned outcome and its
   status separately. Only a ready result belongs to the current session.
   Tickets for the legacy transfer service cannot consume inventory results.
3. For mutations use exactly the next inventory sequence and the last observed
   bag revision. Only `committed` changes items, gear or quest state and
   advances the revision.
   A stale revision, missing stack, occupied slot, incompatible definition,
   insufficient quantity, exhausted counter or full destination consumes the
   inventory sequence and records the rejection. A malformed request, foreign
   owner, stale writer, gap, expired sequence or changed retry produces an error
   without changing the bag or its durable operation stream.
4. To reconcile a lost result, reuse the **exact original request**, including
   the grant limit, on a fresh valid session command. The eight most recent
   operations retain their original status and historical post-operation snapshot.
   `replayed` distinguishes a retry. Inspect again for the current bag. Older
   sequences stay expired across restart. Never turn an unknown outcome into a
   fresh grant.

The sequence belongs to one (StoreId, AccountId, CharacterId) inventory. It is
independent of the account's [economic transfer stream](durable-transactions.md),
character saves, live session sequence and regional epoch. Counters stop at
INT64_MAX. The worker retains one gameplay request per account. A regional
handoff carries the original request, ticket, admission writer and any completed
outcome. A reconnect can collect the prior ticket with fenced delivery and
reconcile using the same durable request. After a worker fault follow
[explicit recovery](durable-recovery.md) and retain the original request.

## Database format

[Store schema 5](durable-store.md) adds one bounded row per written character.
Offline upgrade from schemas 1 through 4 requires a [verified backup](durable-maintenance.md).
No legacy balance becomes an item. The generic engine has no dependency on
Wayfarer content, UI or authoring APIs.

The [private payload codec](../server/storage/src/inventory_codec.cpp) uses
v1 for ordinary bags and v2 for [equipment history](wayfarer-equipment.md#compatibility).
Both use canonical UUID text. [Version 3](architecture/0094-wayfarer-quests.md)
covers quest state or requests. V4 adds [trade receipts](wayfarer-trade.md)
while any remain in the journal. V3 and v4 use 16-byte UUIDs. All
versions hold the store, account and character IDs, a base inventory, up to
eight ordered requests and statuses, and a SHA-256 checksum. V1 and v2 store
the complete latest bag. V3 and v4 store its digest and reconstruct it on replay.
V4 includes the complete ordered trade and both independent statuses. The
peer character resolves to its immutable account in the same store. Verify
both entries agree wherever the peer sequence is still retained. Each trade
uses 131 bytes per journal and the largest complete payload is 3,070 bytes.
The checksum detects corruption. Authority comes from session and writer checks.
The 3,072-byte cap fits the existing SQLite row bound.

Open, backup, restore and migration validate ownership and inventory history.
They replay retained requests from the base using the same inventory rules and
require the recorded statuses and final state to match. Pruning advances the
base and preserves both watermarks. The store commits history and inventory changes
in one transaction and rechecks the writer inside it. See [ADR 0092](architecture/0092-wayfarer-inventory.md).
