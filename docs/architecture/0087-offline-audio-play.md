# 0087. Share offline audio across play hosts

Accepted 2026-12-25 for [24d](../roadmap/audio-plan.md). Extends
[packaged play](0082-packaged-runtime-play.md) and
[scene audio](0086-scene-audio.md).

## Decision

Extract the existing device-free mixer and scene adapter into EngineAudio.
The CPU Tools host and EngineClient both link it. Only EngineAudio and its
private miniaudio target compile with the miniaudio headers and switches.
EngineTools alone retains the source decoders. Core owns value-only script
commands and an optional synchronous publication callback. Server and
Core retain no audio library dependency.

Use one publication boundary for HUD and audio after successful callbacks.
A full offline tick renders exactly 800 stereo frames. No wall clock or
device drives the mixer. Script controls affect the source on self only.
Keep observations separate from source settings, durable state and network
authority. See [offline audio](../audio-play.md).

When a prepared scene contains audio, select startup v3 and bind each
referenced PCM file, including disabled references, to its import key and
file identity. V3 allows audio with or without scripts. Keep v1 static
and v2 scripted packages unchanged. Require the current cache for play and
package preparation. A visual-only capture can still inspect an unbound
scene but cannot publish a package with unresolved audio.

## Consequences

Tools-only builds now need the locked miniaudio archive without window,
graphics or endpoint support. A replacement can briefly retain two sets of
decoded clips. Presentation faults stop the session and preserve the last
published observations. No consumer thread enters Lua or reads the Scene.
