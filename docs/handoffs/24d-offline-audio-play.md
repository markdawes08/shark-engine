# 24d. Offline audio play

2026-12-25. Started on clean `main` at `289dcb6` after
[24c](24c-scene-audio.md). See [audio play](../audio-play.md) and
[ADR 0087](../architecture/0087-offline-audio-play.md).

## Delivered

Editor, SharkAuthor and Runtime share EngineAudio. Client Lua can play,
pause, resume, stop, set volume and set looping on its own source.
Commands publish together after successful callbacks. Play advances 800
stereo frames per completed audio tick. Status and original command receipts
report source, listener, voice and sample observations without ticking again.
Core and Server stay independent of miniaudio.

Startup v3 binds every referenced prepared clip and its attribution, with or
without scripts. Play and export check the current import cache. Runtime
checks the packaged dependency set before replacing a live scene. Loose
launch still rejects audio scenes. Startup v1 and v2 remain supported.

## Verification

Reports below are relative to the ignored `out/24d-work/` directory. The
existing ignore rules cover generated files, local builds and the roadmap.

- Windows Debug built the affected hosts including Editor, SharkAuthor,
  SceneRunner, ExportContent and Runtime. Tools-only SharkAuthor and
  runtime-only Release also built. The Server-only build passed. `primary.xml` covers the mixer, Lua,
  shared simulation, Editor adapters, package loading and authoring.
  The first FeatureWorld process check caught an incomplete expected API
  list. After adding the six calls it passed in `integration.xml`, alongside
  client export and source document dependency checks. `qualification.xml`
  adds scene coverage and a subsequent package rerun. Across the three
  reports 23 distinct checks passed and one timed out.
- Windows `shark.tooling.storage-dependencies` reached its unchanged
  240-second timeout after four passes, including the Runtime and Tools case.
  The remaining Server-only case passed separately in 99 seconds with the
  same configuration (`storage-remaining.log`). The combined result remains
  a timeout. The full suite passed on WSL (`wsl-storage/tests.xml`).
- Retained WSL Ubuntu `linux-asan-ubsan` passed 11 focused checks
  (`wsl-checked/tests.xml`). The parity fixture checks matching Editor and
  Runtime observations over seven ticks, original terminal receipts and
  stale source rejection. Failed replacement leaves the prior clip playing.
  Windows and WSL (`wsl-retrigger/tests.xml`) also checked a two-tick clip
  with one nonzero sample. Stop and play in the same callback replayed the
  first sample immediately, and the voice then finished on time.
- All 37 Python runtime package checks passed. A temporary FeatureWorld copy
  imported a synthetic WAV and exported a scripted source and listener.
  The old shader receipt failed validation against the current lock. Rebuilding
  the offline validation tools and scene shaders produced current receipts.
  Initial standard-user runs could not access developer build inputs or
  find the staged package. After separating export from inspection, a
  standard user inspected a relocated Release package in a fresh Unicode
  path from an empty working directory with the source project removed.
  The manifest matched before and after inspection. See
  `cpu-package-37417c05b1/isolated-standard.json` and `inspection.json`.

Manual interaction is deferred under [BL-24C-UI-01 and BL-24D-UI-01](../backlog.md#deferred-items).
No audio endpoint or GPU was required for these checks. Full REQ-24 stays NOT_RUN.

## Next

[24e](../roadmap/audio-plan.md) maps committed replicated events to local
playback. Keep gameplay authoritative on Server. Check duplicate, late,
corrected and reconnected traffic and regional handoff. Windows output and
audible FeatureWorld examples follow in 24f and 24g.
