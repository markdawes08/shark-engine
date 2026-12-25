# 24b. Offline audio mixer

2026-12-25. Started on clean `main` at `7bf3cf6` after [24a](24a-audio-clips.md).
The [offline mixer](../audio-mixer.md) is complete. Full REQ-24 stays NOT_RUN.

## Delivered

EngineClient shares immutable prepared sounds across 32 independent voices.
The owner queues up to 128 commands. Each render consumes one FIFO snapshot,
converts source rates to 48 kHz stereo, mixes through miniaudio and clips
once. Play, pause, resume, volume, loop changes, stop and stop-all use
checked mixer, slot and generation identities. Terminal observations let
the owner collect or reuse buffers after their last consumer access.
[ADR 0085](../architecture/0085-offline-audio-mixer.md) covers ownership.

## Verification

Selected `shark.client.audio-mixer` and `shark.client.audio-buffer` after
inventory. Built `Tests` with the Windows developer wrapper and in the
retained WSL Ubuntu sanitizer build. Local reports are in `out/24b-work/`.

- Windows Debug passed both CTest entries in 0.12 s (`audio-loop.xml`).
  The Windows dependency boundary passed in 3.36 s (`boundary.xml`).
- WSL `linux-asan-ubsan` passed both in 0.09 s with leak detection and
  halt on error (`wsl-loop/tests.xml`). Each profile exercised the same
  ten cases. These include exact mixed samples, a split 44.1 kHz read,
  loop re-entry, queue and pool exhaustion, stale handles, weak lifetime
  checks and 256 slot reuses with a separate consumer thread.
- Initial runs on both profiles (`audio.xml`, `wsl/tests.xml`) failed on
  repeated wraps of a one-frame custom loop. The generic data-source read
  ended short. The buffer now reads the first contiguous span and at most
  one loop period, then repeats that period in caller storage. The original
  2,048-frame case passes unchanged.

No new dependency, format, package or generated path was introduced.
Existing ignore rules cover the build and reports. This selection checks
offline behavior. It does not measure real-time deadlines, race freedom or
audible output. No GPU, endpoint or manual UI work was needed.

## Next

[24c](../roadmap/audio-plan.md) adds AudioSource and AudioListener, scene
round trips, origin-relative spatial attenuation and teardown. Keep voice
handles out of source and wire data. The audio consumer receives bounded
presentation commands and never reads the Scene. Manual UI testing stays paused.
