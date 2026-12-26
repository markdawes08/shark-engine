# M07a. Wayfarer item and quest authoring

2026-12-25. Started on clean `main` at `73f91a5` following
[24g](24g-audio-acceptance.md). See [ADR 0090](../architecture/0090-wayfarer-catalog.md),
the [catalog contract](../wayfarer-catalog.md) and the
[M07 checkpoints](../roadmap/reference-game-plan.md).

## Delivered

`SharkWayfarer` owns typed item, gear and defeat quest definitions outside
Core. The [Snow Pass sample](../../assets/Wayfarer/Wayfarer.sharkproject)
and [public example](../../examples/wayfarer.py) create the same content.
The Editor tab and SharkAuthor share `wayfarer.read`, `wayfarer.validate`
and `wayfarer.write`. Discovery advertises each schema. One catalog binds
both project and scene IDs and uses a single exact file revision.
A missing NPC can be repaired. A missing write receipt requires readback.
Scene save, undo and player state are separate. The coverage manifest
records the feature and all three commands against dedicated fixtures.

## Focused verification

Evidence under `out/M07a-work/`. Windows Debug used `tools/windows_dev.ps1`
with `cmake --build --preset windows-debug --target SharkAuthor SceneRunner
Editor EditorGuiTests EditorProjectSessionTests AuthoringProtocolTests --parallel 5`.
The final build passed in `scene-id.log`. Selected CTest runs used
`--no-tests=error --output-on-failure`.

- Windows Debug passed 8/8 in 24.92 s (`primary.xml`). These were
  `shark.boundary`, its fixture and headers, the Wayfarer panel,
  project session and GUI adapter, authoring protocol and process tests.
  The process suite compared the generated project, scene and catalog
  with the checked-in sources. The panel test suppressed one successful
  receipt, rejected different saved content and recovered an exact match.
- Source dependency checks passed in 145.32 s (`dependencies.xml`).
  Scene qualification passed in 10.72 s (`coverage.xml`) with all three
  terminal surfaces in the independent inventory.
- The retained WSL2 Ubuntu ASan/UBSan build used SharkAuthor and
  EditorProjectSessionTests. The first process run used binaries compiled
  before the new scene ID field and failed two expectations
  (`wsl-checked/tests.log`). Rebuilding with the field passed 3/3 in
  5.19 s (`wsl-scoped/tests.xml`). This covered the boundary, headless
  panel and public protocol. The later comparison against the saved
  sample files ran on Windows. The three new C++ objects reference
  both sanitizer runtimes (`instrumentation.log`).
- Pinned C++ formatting, contract self-tests, repository checks and
  `git diff --check` passed after adding this handoff.

The change affects local CPU authoring. There was no graphics, device
playback, packaging or live player run. Native Editor interaction is
NOT_RUN under [BL-M07A-UI-01](../backlog.md#deferred-items).

## Next

M07b covers authenticated character selection, world entry and reconnect.
Reuse the existing session, character and regional owners. Keep NPC source
IDs separate from live entities and item definitions separate from owned
items. Full REQ-M07 remains NOT_RUN until the remaining gameplay, UI and
two-player checks are complete.
