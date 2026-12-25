# 22b. Shared offline play timing

2026-12-24, initially clean `main` at `523edd9`. Follows the
[play mode plan](../roadmap/play-mode-plan.md) and [22a](22a-play-lifecycle.md).

## Delivered

[ADR 0078](../architecture/0078-offline-play-timing.md) moves the Editor's
scheduler into PlaySession. Both adapters use the same 60 Hz clock, Lua,
native step and contact path. [Protocol v1](../physics-preview.md#offline-clock)
adds optional `now_ns` on start and sequenced `poll`, `pause`, `resume` and
`single_step`. Omit the start sample for paused 1?8 tick batches. Each poll
has one receipt and shares the existing operation log budget across its
ticks. A rejected transition spends no sequence. Exact replay returns the
original timing, events, logs and completed tick count.

The Editor sends window blocks separately from the user's run mode. Idle
paused frames keep inspection results. After a step or a window block,
hold the committed pose until a new tick supplies a fresh pair of poses.
This prevents a one-tick visual rewind during resume. The tests check the
interpolation input headlessly. No Core scheduler, Server, source or
prepared content format changed.

## Verification

Used `tools/windows_dev.ps1` for `cmake --build --preset windows-debug`
with SharkAuthor, Editor, EditorPhysicsTests, EditorPrefabTests, EditorGuiTests,
Tests and AuthoringProtocolTests. Selected from the CTest inventory with
`-R`, `--no-tests=error`, `--output-on-failure` and `--output-junit`.
Local evidence is under `out/22b-work/`.

| Selection | Result | JUnit |
| --- | --- | --- |
| Windows Debug Editor physics, prefabs, headless GUI adapter, Core timing, protocol unit, protocol and editing processes | 7/7 in 15.84 s | `debug.xml` |
| WSL Ubuntu Clang ASan and UBSan with leak detection, Editor physics and two authoring processes | 3/3 in 4.54 s | `wsl/tests.xml` |
| WSL after the pose hold and incomplete pass reporting changes, Editor physics and editing process | 2/2 in 3.04 s | `wsl-hold/tests.xml` |

The Editor observed eight commits and seven discarded ticks after a
clamped stall. Real terminal pipes verified a lost poll reply, changed
retry rejection, clock regression, exact Lua ticks and original partial
batch failure. Both coverage mappings now reference the clock decision.
Existing ignore rules cover build outputs, scratch files and local evidence.

## Next

22c finishes discovery, control feedback and recovery, compares the same
sequence through both adapters and records the deferred native UI checks.
Manual UI remains paused. Connected Server and FeatureWorld acceptance
belong to 22d. Full REQ-22 remains NOT_RUN.
