# 0089. Send completed mixer blocks to Windows playback

Accepted 2026-12-25 for [24f](../roadmap/audio-plan.md). Extends
[offline play](0087-offline-audio-play.md) and the
[audio dependency boundary](0002-dependencies.md#audio-import-and-runtime-boundary).

## Decision

The simulation already owns voice changes and exact 800-frame ticks. A second
render from a device callback would advance a sound twice and make terminal
observations depend on the device. Keep the simulation as the only mixer
consumer. Hand a copy of its final stereo samples to an optional host output.
The client drains a bounded queue into shared WASAPI playback.

Only Windows clients link the WASAPI profile of the locked miniaudio source.
Build the same mixer with device I/O disabled for CPU tools and WSL. Select
one implementation per executable and reject mixed profiles at configure
time. Keep source decoding in Tools and device ownership outside Core.

## Consequences

The host can lose samples during stalls, bursts or device changes. It cannot
lose a gameplay tick or replay an effect to make up for them. Starting,
probing and joining an endpoint can take time on the host thread. The audio
callback does none of that work. Reopen the current default on recovery,
discarding the previous endpoint's backlog. Keep the
[output counters](../audio-output.md) separate from simulation observations.
A successful stream proves callback delivery. Audibility requires a listener.
