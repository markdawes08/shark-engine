# Offline play acceptance

Run these checks with Tools, Server and tests enabled. Both use local scratch
projects. The [control contract](physics-preview.md) defines the receipts and
[client movement](client-movement.md) defines prediction and recovery.

## Saved play lifecycle

Run `shark.tools.featureworld` and `shark.tools.featureworld-process`. To isolate
the new case with the native runner, supply an existing writable scratch parent.

```powershell
build/windows-debug/bin/SceneRunner.exe --case featureworld.play-lifecycle --project assets/FeatureWorld/FeatureWorld.sharkproject --workspace out --ticks 3 --hz 20 --seed 1337
```

The case creates a saved copy with a dynamic cube and a client script, then
renames the cube without saving. Failed initialization must return the script
path and leave the idle generation intact. Repair the script using its exact
text revision. Twice, start from that dirty edit, pause across elapsed time,
step once and stop. Require fresh runtime identities, the original pose and
velocity, one tick of gravity and one Lua update per lifetime. Retrying Start,
Step or Stop must return the original receipt. Compare the authored entity,
revision, dirty flag, history, mutation state and saved files after teardown.

The runner's three outer ticks check its own saved baseline. The two play
sessions have separate clocks. The process fixture also selects the case
individually and checks missing workspace rejection and scratch cleanup.

## Connected isolation

Run `shark.server.play-acceptance`. This CPU fixture interleaves the Editor
play adapter over a FeatureWorld copy with a separate 20 Hz server scheduler,
native movement, SQLite character authority and two authenticated loopback
connections. The clients exchange prediction inputs, corrections, replica
updates and acknowledgements over TLS. The host supplies independent clock
samples without sleeps.

| Server tick | Offline session | Connected mover X (m) | Expected observation |
| --- | --- | ---: | --- |
| 1 | Paused at 0 after ten seconds | -0.3 | First input reconciles and the observer samples both bodies |
| 2 | Single step to 1 | -0.6 | Another correction and snapshot arrive |
| 3 | Paused at 1 | -0.6 | Disconnect fences queued input, suspends prediction and leaves the observer live |
| 4 | Still paused at 1 | -0.9 | Fresh login and movement stream reject the old correction and accept a new input |
| 5 | Stopped and project released | -1.2 | Both clients still advance |

The second body starts at X = 2 m and moves 0.1 m each tick, including tick 3.
Check both presented positions and acknowledge each update. The movement and
physics counts must agree. The local play clock stops at one tick and the
project state stays unchanged.

The test composes the real owners in one process. It covers sampled client
presentation and explicit reconnection. Separate-process gameplay is covered
by [M04e](gameplay-acceptance.md). Actual desktop controls and focus behavior
remain under [BL-22C-UI-01](backlog.md#deferred-items).
