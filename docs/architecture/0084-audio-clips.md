# ADR 0084. Prepare short audio clips as PCM

Accepted 2026-12-25 for 24a. Implements the [audio dependency boundary](0002-dependencies.md#audio-import-and-runtime-boundary)
through the [development cache](0026-development-asset-cache.md).

## Decision

Decode one client WAV or Ogg Vorbis file in EngineTools. Preserve source
rate and channel order. Put optional loop points in normalized importer
settings so a loop edit changes cache identity. Validate the complete
[prepared clip](../audio-clips.md) in Core before publication and again
on use. Version 1 is disposable development data. Reimport incompatible
versions from source.

EngineClient owns the loaded samples for the lifetime of its miniaudio
buffer. A read advances a private cursor without opening a device. Disable
miniaudio's file decoders, resource manager and device I/O for this step.
Runtime redistributes the miniaudio notice. The Server build resolves
none of the [audio libraries](../dependencies/audio.md).

## Consequences

A single clip uses at most 480,000 float samples. This fits the existing
per-artifact limit and gives the future mixer a known memory cost. At
48 kHz this allows ten seconds of mono or five seconds of stereo.
Long tracks need a separate streaming design. Rate conversion, shared
voice storage, callback ownership and device lifetime belong to the
[following checkpoints](../roadmap/audio-plan.md).
