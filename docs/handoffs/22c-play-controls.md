# 22c. Offline play controls

2026-12-24, initially clean `main` at `d7f9ba2`. Follows the
[22b clock](22b-play-timing.md) and [play mode plan](../roadmap/play-mode-plan.md).

## Delivered

[ADR 0078](../architecture/0078-offline-play-timing.md) and the
[protocol contract](../physics-preview.md#completion-and-recovery)
describe the additive version 1 fields. Discover `offline_play` and use
`scene.physics`. Status lists current controls and the retained Stop
summary. A completed operation has its own success, state and tick.
A rejected request reports whether the owner may have admitted work.

The Editor shows run, pause, window suspension, single-step completion,
faults and the final Stop tick. Missing files and failed initialization
leave edits available. Pending operations keep their exact input. Recovery
checks that a replayed Start is still live, pauses a recovered running
session and accepts a repeated Stop without rerunning teardown. During
uncertainty, automatic polls and viewport interaction stay suspended.
Script shutdown errors remain visible after returning to editing.

The Editor adapter and a real SharkAuthor process both use the
[nine controls](../../tests/fixtures/play_controls.json) as independent
expected values. They finish at tick three and return to edit mode. The
process uses temporary FeatureWorld copies. The adapter uses its own
script and physics fixtures. Updated both preview coverage mappings.
The scheduler, connected Server and file formats are unchanged.

## Verification

Used `tools/windows_dev.ps1` with `cmake --build --preset windows-debug`
for SharkAuthor, Editor, EditorPhysicsTests, EditorGuiTests, EditorPrefabTests
and AuthoringProtocolTests. Selected from the CTest inventory with `-R`,
`--no-tests=error`, `--output-on-failure` and `--output-junit`.
The first Windows and WSL builds rejected comparing a string directly
with a JSON value. Explicit string reads fixed both. The build logs and
selected results are under `out/22c-work/`.

| Selection | Result | JUnit |
| --- | --- | --- |
| Windows Debug Editor physics, headless ImGui adapter, prefabs, protocol unit, protocol and editing subprocesses | 6/6 in 15.04 s | `debug.xml` |
| WSL Ubuntu Clang ASan and UBSan with leak detection, Editor physics and both subprocesses | 3/3 in 4.72 s | `wsl-rebuild/tests.xml` |

The recovery fixture drops Start, single-step and Stop replies after actual
dispatch. It verifies one fixed callback, one shutdown diagnostic and a
settled edit state. The headless GUI fixture activates the play controls
and still checks the inspection overlay. Existing ignore rules cover
generated evidence and keep the shared JSON fixture eligible for Git.

## Next

22d covers FeatureWorld lifecycle acceptance and independent connected
world progress, snapshots, disconnect and recovery. Native interaction
is deferred under [BL-22C-UI-01](../backlog.md#deferred-items).
Full REQ-22 remains NOT_RUN.
