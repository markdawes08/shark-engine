# 24g. FeatureWorld audio acceptance

2026-12-25. Started on clean `main` at `bf42492` after
[24f](24f-audio-output.md). See [audio acceptance](../audio-acceptance.md),
[ADR 0024](../architecture/0024-headless-scene-runner.md#24g-amendment)
and the [audio plan](../roadmap/audio-plan.md).

## Delivered

[FeatureWorld Audio](../../assets/FeatureWorld/Audio/Audio.sharkproject)
uses one original, MIT-licensed impact for a spatial beacon and a local
Lua reply. The [terminal example](../../examples/featureworld_audio.py)
imports a fresh copy and reports the two voices through SharkAuthor.
The 25-case CPU suite keeps the four saved baseline entities unchanged.
Two new cases check distance gain, voice and asset release, script commands
and loop position on controlled PCM.

## Silent verification

Evidence is under `out/24g-work/`. Windows commands used
`tools/windows_dev.ps1`, the Windows Debug preset and focused CTest
selections with `--no-tests=error --output-on-failure`.

- `primary.xml` passed 15 checks in 55.56 s. These cover the dependency
  boundary, Lua, audio import, PCM, mixer, scene, combat, simulated device
  faults, FeatureWorld, Editor play parity, prepared startup and export.
  The two 61-tick runs compared every stereo block with packaged Runtime.
  Unloading with live voices released the output exactly once.
- `terminal.xml` passed the authoring workflow family in 3.03 s. It covers
  both the existing triangle example and beacon import and controls through
  the public pipes.
- Scene qualification passed in 11.26 s (`qualification.xml`), bringing
  the Windows total to 17. The coverage audit checks both new case IDs,
  component mappings and six Lua controls. Formatting, repository, contract
  and diff checks passed. Existing ignores cover scratch and package evidence.
- Retained WSL Clang ASan/UBSan passed Editor physics parity, FeatureWorld
  and its process suite in 13.06 s (`wsl-checked/tests.xml`).
- Checked the protected Release Runtime target, reused the 24f verified
  shaders with unchanged inputs and exported a fresh startup v3 project.
  Both sources shared one prepared clip. All 48,000 samples matched the
  normalized WAV. CPU inspection passed after standard-user relocation
  outside the checkout. See `cpu-package-60410d4789/inspection.json`.
  The manifest SHA-256 was
  `8a41ac1fae57102ec7db0f5cbd839450310692131cbeb66655b649de86a68796`.
  Temporary deployment copies were released.

Use [24e](24e-combat-audio.md) for unchanged replicated combat behavior
across regional handoff and [24f](24f-audio-output.md) for native callbacks
and the failed listening check. No device playback, GPU run or manual UI
was performed here.

## Remaining acceptance

Full REQ-24 stays NOT_RUN. The [backlog](../backlog.md#deferred-items)
preserves the failed 24f listening check and unperformed 24g listening
and 24c/24d UI checks. Keep manual UI and audible testing paused until
explicitly resumed. M07 follows in manifest order under the
[MMORPG plan](../roadmap/mmorpg-plan.md).
