# Assignment 22. Offline play mode

Extend the [shared preview](../physics-preview.md) from 18e and 19d.
One project owns the authored Scene and one optional play session. Both
the Editor and the terminal use that project. The [MMORPG plan](mmorpg-plan.md)
keeps the connected Server clock independent of local controls.

| Checkpoint | Scope |
| --- | --- |
| 22a | [Play session lifetime](../handoffs/22a-play-lifecycle.md). Initialize a separate runtime Scene, scripts and physics from one frozen capture. Discard on stop, failure or close. Verify restart, source isolation and cleanup. |
| 22b | [Shared offline timing](../handoffs/22b-play-timing.md). The retained play owner uses Core's OfflineScheduler for both adapters. Pause admits no elapsed time, resume avoids catch-up and one paused step advances exactly one fixed tick. Preserve explicit batch stepping and original operation receipts. |
| 22c | Finish the Editor and terminal workflows over the shared transitions. Expose discovery, current state, completion and error recovery. Check the same sequence through both adapters. Record paused native UI checks in the [backlog](../backlog.md). |
| 22d | Run connected acceptance with FeatureWorld play sessions, repeated stop and restart, dirty edits, exact retries and failed initialization. Verify local pause, step and stop cannot halt connected world ticks, snapshot processing or disconnect and recovery. |

Play changes are discarded. Applying them back requires a separate design and
tests. Keep game input and HUD work in 23. Follow the [testing policy](../testing-policy.md)
and [human and terminal plan](human-agent-plan.md). Full REQ-22 stays NOT_RUN
until its acceptance criteria pass.
