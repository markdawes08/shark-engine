# Wayfarer quests and loot

In [Snow Pass](wayfarer-catalog.md), interact with Warden Mira, defeat a
frost wolf and claim two trail rations. The player who lands the lethal
strike earns progress. If the whole reward cannot fit, the quest stays
ready to claim. Inspect the character's [inventory](wayfarer-inventory.md)
to see the confirmed objective, defeat count and claim status.

## Host sequence

The [Wayfarer adapter](../games/wayfarer/server/include/shark/wayfarer/quests.hpp)
runs on the persistent [regional owner](region-world.md). Use the character's
confirmed bag, its current grant and the catalog from the trusted host.

1. Register the two checked native roots using `bind_npc` with `NpcRole::giver`
   and `NpcRole::enemy`. Supply distinct `QuestNpc` bindings between authored
   IDs and the corresponding stable world entities. Restore the same world
   IDs when loading the game again. A new combat life keeps its world ID.
2. Submit the player's interaction through `submit_combat`. After the successful
   step, call `QuestChange::accept` with the selected quest and the bindings.
   It verifies the player's interaction and the registered enemy, then fixes
   the target, required count and reward rule. Catalog changes apply to new
   acceptances. Each character can retain up to 16 distinct quests, including
   completed ones.
3. On a lethal melee hit, call `QuestChange::credit` for each matching active
   quest. The server matches the current writer and the last completed tick's
   event against the accepted target. Each credit retains the enemy life and
   expected prior defeat count. Queuing a strike, landing a nonlethal hit or
   observing someone else's kill grants nothing.
4. For both changes, capture the event **before the next tick**. Keep the
   returned value while an earlier bag request settles. In order, call
   `prepare` once the previous operation is resolved, with the latest confirmed
   inventory. Submit the resulting request through `RegionWorld::submit_inventory`
   using a fresh session command. Take the original ticket through
   `take_inventory`. Preserve the same request for retries. Allow one
   outstanding change per quest and settle its credit before admitting another
   objective for that quest. A failed tick cannot supply a new event.
5. At the required count, use `prepare_bag_intent` with `ClaimQuest{quest}`,
   the next inventory sequence and the confirmed revision. The player chooses
   only the quest ID. The store uses the saved grant and marks the quest
   claimed in the same transaction. A claim requires no second kill or trip
   to the giver.

## Recovery

| Observation | Handling |
| --- | --- |
| Earlier bag edit in flight | Keep the captured change. Assign its sequence after the earlier edit settles. Repeated preparation returns the original assigned request. |
| Disconnect or lost reply | Reconnect to the same character, collect any old ticket with its actual delivery status and reconcile the exact request. A fenced reply belongs to the old session. |
| Unknown commit | Follow [storage recovery](durable-recovery.md). Retry the identical request. An expired receipt calls for inspection of the current journal. |
| Confirmed full bag | Make space and submit a new claim with a fresh sequence. An exact retry still returns the old capacity rejection. |
| Claimed | The permanent flag prevents another payout even after all eight original operation receipts have expired. |

The character and quest identify the entitlement. An individual inventory
sequence identifies one attempt. A replay returns its historical snapshot.
Inspect again for current state. Captured events awaiting admission are host
memory. A process crash before submission can lose that progress. The
durability guarantee starts with the store transaction.

## NPC life and scope

The existing [combat owner](authoritative-combat.md) checks the player's
session, action order, cooldown, current body, range, line of sight and Lua
decision. Givers accept interaction. Enemies accept melee strikes and have
100 health and zero armor. The ordinary player projectile path is unchanged.
A death removes the body and withdraws the replica. At 60 ticks the enemy
can return at its original spawn once traversal is ready, with a new body,
combat ID and grant. A stale life cannot receive another strike.

This is the co-located server gameplay API. HUD and client controls follow
in M07h and M07i. The [connected case](../tests/wayfarer_quest_cases.hpp)
uses two authenticated players and an in-memory catalog matching the sample
rules. [Storage tests](../tests/storage_inventory_tests.cpp) also cover larger
objectives, a full journal, capacity and uncertain commits. See
[ADR 0094](architecture/0094-wayfarer-quests.md) for compatibility.
