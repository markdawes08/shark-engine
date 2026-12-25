# Assignment 22. Offline play mode

Extend the [shared preview](../physics-preview.md) from 18e and 19d.
One project owns the authored Scene and one optional play session. Both
the Editor and the terminal use that project. The [MMORPG plan](mmorpg-plan.md)
keeps the connected Server clock independent of local controls.

| Checkpoint | Scope |
| --- | --- |
| 22a | [Play session lifetime](../handoffs/22a-play-lifecycle.md). Initialize a separate runtime Scene, scripts and physics from one frozen capture. Discard on stop, failure or close. Verify restart, source isolation and cleanup. |
| 22b | [Shared offline timing](../handoffs/22b-play-timing.md). The retained play owner uses Core's OfflineScheduler for both adapters. Pause admits no elapsed time, resume avoids catch-up and one paused step advances exactly one fixed tick. Preserve explicit batch stepping and original operation receipts. |
| 22c | [Play controls](../handoffs/22c-play-controls.md). Both adapters share state, completion and recovery over one tested sequence. Native checks are deferred under [BL-22C-UI-01](../backlog.md#deferred-items). |
| 22d | [Play acceptance](../handoffs/22d-play-acceptance.md). Saved FeatureWorld covers repeated play, failed initialization, dirty edits and retries. Two authenticated loopback clients exercise server progress, prediction, snapshots and recovery alongside offline controls. |

Play changes are discarded. Applying them back requires a separate design and
tests. Keep game input and HUD work in 23. Follow the [testing policy](../testing-policy.md)
and [human and terminal plan](human-agent-plan.md). The [automated checks](../play-acceptance.md)
pass. Full REQ-22 stays NOT_RUN pending the deferred native checks above.
