# M07. Wayfarer

Build one small MMORPG loop on the existing session, gameplay, region,
persistence and presentation services. Follow [the M07 gate](mmorpg-plan.md#m07---small-mmorpg-reference-gameplay-and-ui)
and [ADR 0090](../architecture/0090-wayfarer-catalog.md). Each new authoring
operation must be available through both the Editor and the public terminal
service. Keep player input separate from those development commands.

| Step | What it delivers |
| --- | --- |
| [M07a](../handoffs/M07a-wayfarer-catalog.md) | The [Snow Pass project](../wayfarer-catalog.md), item and quest definitions, shared validation, save and reopen. Native interaction is deferred under BL-M07A-UI-01. |
| [M07b](../handoffs/M07b-wayfarer-entry.md) | [Authenticated character selection and world entry](../wayfarer-entry.md), client recovery state and reconnect with the same writer and retained life. |
| [M07c](../handoffs/M07c-wayfarer-inventory.md) | [Durable inventory](../wayfarer-inventory.md) with 16 slots, catalog grants, stacking, split and merge. Full bags and stale revisions retain their original rejection on retry. |
| [M07d](../handoffs/M07d-wayfarer-equipment.md) | [Equip and unequip owned gear](../wayfarer-equipment.md), apply server combat modifiers and replicate visual choices through CharacterAppearance. |
| [M07e](../handoffs/M07e-wayfarer-quests.md) | [NPC combat and quest loot](../wayfarer-quests.md) with enemy respawn, durable progress and one-time rewards across handoff, retries and reconnect. |
| [M07f](../handoffs/M07f-wayfarer-trade.md) | [Two-player trade](../wayfarer-trade.md) with revised offers, two confirmations and atomic settlement. Both inventories retain the original exchange for recovery. |
| [M07g](../handoffs/M07g-wayfarer-social.md) | [Party membership and chat](../wayfarer-social.md), with visibility across a regional handoff and bounded authenticated delivery. |
| [M07h](../handoffs/M07h-connected-replicas.md) | [Connected HUD](../wayfarer-connected-hud.md), quest views, target cycling and [replica proxies](../wayfarer-connected-replicas.md) are implemented for the local graphical host. Verified scene/world alignment, character rigs, player picking and actual UI focus remain open. |
| M07i | Inventory, equipment, trade, party and chat controls. Show durable results, rejection and recovery, with keyboard and text focus. |
| M07j | Two distinct authenticated local clients complete the loop across an internal boundary with trade in flight, party visibility and correct logout and reconnect. Exercise concurrent rewards and trades, ownership failures, full inventory, disconnects and chat limits. |

Full REQ-M07 remains NOT_RUN. Keep manual UI and listening checks paused
until the user resumes them. Record outstanding interaction in the
[backlog](../backlog.md#deferred-items) and use the [testing policy](../testing-policy.md)
for focused automated checks. M09 owns wider MMOWorld qualification.
