# 24f. Windows audio output

2026-12-25. Started on clean `main` at `a4b3473` after
[24e](24e-combat-audio.md). See [Windows playback](../audio-output.md)
and [ADR 0089](../architecture/0089-audio-output.md).

## Delivered

Editor Play and packaged Runtime now deliver a copy of each completed
stereo block to the default WASAPI endpoint. The host owns startup, loss,
device changes and shutdown. Playback failures leave voice clocks and
simulation receipts intact. Terminal play remains silent. Each Windows
binary uses one matching miniaudio profile. Server links neither.

## Endpoint evidence

**Audible check failed.** On this PC the default console and multimedia
endpoint was FxSound Speakers (FxSound Audio Enhancer). The user missed
the first 300 ms diagnostic and reported no audible tone on the requested
repeat. Read-only inspection showed FxSound active and unmuted at full
endpoint volume. This does not establish the downstream routing or cause.
No device settings changed. The user then paused audible checks. Keep
[BL-24F-AUDIO-01](../backlog.md#deferred-items) open until explicitly resumed.

The opt-in `AudioDeviceSmoke` probe passed its automated checks. In silent
mode the actual device consumed 60,000 frames, closed, reopened and consumed
another 4,800. The two tone runs each counted 14,398 nonzero frames during
the first stream and no additional signal after restart. Each run dropped
zero submitted frames. See `silent.log`, `tone-first.log` and `tone.log`
under the ignored `out/24f-work/`. Missing and changed devices, stalled
callbacks, retries and recovery used a fake backend and clock. No system
endpoint switch was attempted.

## Verification

- Windows Debug built Editor, Runtime, SharkAuthor, ExportContent, Tests,
  EditorPhysicsTests and AudioDeviceSmoke with `tools/windows_dev.ps1`.
  Nine selected checks passed in 7.12 s (`targeted.xml`). Retained WSL
  Clang ASan/UBSan passed the same nine in 5.76 s (`wsl-rerun/tests.xml`).
  These cover the queue, recovery, mixer, PCM, scene and combat audio,
  Editor and Runtime sample parity, scene launch, package and boundaries.
  WSL first caught a signed iterator offset. The callback now fills a subspan.
- Windows source dependency checks passed in 156.16 s (`dependencies.xml`).
  Scene qualification passed in 10.33 s (`qualification.xml`), bringing
  the Windows total to 11. Formatting, contract, repository and diff checks
  passed. Inspected generated links for CPU, client and mixed hosts. Configuration
  now rejects both mixer profiles in the same executable.
- Rebuilt the runtime-only Release target and verified both scene shaders
  against the updated lock. Exported startup v3 with client PCM and Lua,
  relocated the package and passed isolated standard-user CPU inspection
  (`cpu-package-501fe459a3/inspection.json`). The first scratch directory
  blocked the standard account. Repeating with an inherited project folder
  fixed access without changing permissions. No GPU or Editor UI was used.

## Next

24g owns FeatureWorld examples, repeated play, unload and export acceptance.
Keep all checks silent until the user resumes audible testing. Manual UI
remains paused separately. Full REQ-24 stays NOT_RUN.
