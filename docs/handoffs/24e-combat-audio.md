# 24e. Combat audio

2026-12-25. Started on clean `main` at `f8ada42` after
[24d](24d-offline-audio-play.md). See [combat audio](../combat-audio.md)
and [ADR 0088](../architecture/0088-combat-audio.md).

## Delivered

EngineAudio now plays optional local one-shots for confirmed strike hits,
projectile hits and successful interactions. CombatAudio hands verified
replies to its single CombatClient. It shares the committed update and
read-only cache with other consumers. Local admission failures report
drops without losing the original effects or replaying them later.

The client chooses prepared sounds and volume. Results have no impact
position or individual timestamp, so playback is nonspatial and a late
contiguous batch can play together. Server, Core, wire formats, content,
Lua and the package format are unchanged. The new `audio.combat` entry
maps the public client feature to its behavior checks.

## Verification

Used `tools/windows_dev.ps1` with `cmake --build --preset windows-debug`
for Tests and SeamlessWorldTests. Selected CTests used the matching
preset, `--no-tests=error` and `--output-on-failure`. Reports under
`out/24e-work/` are covered by the existing ignore rules.

- Windows Debug passed the seamless-world test in 5.54 s (`world.xml`).
  The six checks in `primary.xml` passed in 4.90 s. They cover combat
  audio, the mixer, combat client, wire protocol, prediction and boundaries.
  Scene qualification passed in 10.94 s (`qualification.xml`), bringing
  the Windows total to eight. Formatting, contract, repository and diff
  checks passed.
- Retained WSL Ubuntu Clang `linux-asan-ubsan` built both targets and
  passed six checks in 13.32 s (`wsl-checked/tests.xml`). These include
  the connected world and the same primary selection except combat wire.
- The focused cases compare PCM and outcome counts on late batches,
  duplicates, corrections, gaps, rejection, explicit resync and a synthetic
  reconnect with reused action IDs. With 31 reserved slots, one of three
  new starts fits. The other two remain dropped after slots free up.
- The near and far world runs verify one projectile pulse, then silence,
  through real Server process transfer and recovery, movement corrections
  and seeded loss, duplication and reordering of verified observations.
  The projectile in flight produces no early sound. Server retains no
  audio dependency.

These are focused CPU checks. No device, manual UI, GPU, package or
deployment change was needed for this increment. Manual UI remains
paused under [BL-24C-UI-01 and BL-24D-UI-01](../backlog.md#deferred-items).
Full REQ-24 stays NOT_RUN.

## Next

[24f](../roadmap/audio-plan.md) adds Windows endpoint output and recovery.
Keep the offline render path, join the consumer before destroying owners
and distinguish actual audible output from simulated device failures.
24g covers the connected FeatureWorld examples.
