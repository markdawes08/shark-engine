# ADR 0085. One client mixer for offline and device playback

Accepted 2026-12-25 for 24b. Extends [prepared clips](0084-audio-clips.md)
and follows the [callback rules](0001-targets-and-boundaries.md).

## Decision

Use a fixed 48 kHz stereo float output in EngineClient. The host supplies
the output span. Offline callers advance playback by rendering frames.
A future device adapter will submit bounded blocks to the same function.
The mixer owns no clock, device, Scene, Lua state or worker.

Share validated sound data between independent voice cursors. The creating
thread reserves a slot and binds a miniaudio buffer before publishing a
start. One consumer reads a fixed command ring and mixes into caller storage.
The [ordinary completion queue](../time-and-work.md) takes a lock, so it
cannot serve this callback. Publish each voice observation in one lock-free
word. Release the borrowed buffer before publishing terminal state. Reclaim
storage only on the owner.

## Consequences

The [mixer contract](../audio-mixer.md) fixes 32 voices, 128 commands and
2,048 frames per block. These are initial client limits. Saturation rejects
new work and protects playing voices. Integer phase preserves timing across
blocks. Linear interpolation and final clipping suit short prepared effects.
This decision makes no claim about hardware latency or audible quality.
Spatial attenuation and endpoint handling follow in the [audio plan](../roadmap/audio-plan.md).
