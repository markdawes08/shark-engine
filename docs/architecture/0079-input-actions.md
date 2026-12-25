# ADR 0079. Local input actions at fixed ticks

Accepted 2026-12-25 for 23a. Extends the [simulation and input rules](0005-simulation-and-rendering.md)
and the [offline clock decision](0078-offline-play-timing.md).

## Decision

Keep keyboard and mouse identities in EngineClient. Its action map resolves
a consumed raw snapshot once per fixed simulation tick. A physical control
has one owner in a mapping. Multiple controls can sustain one action. Resolve
ambiguous changes between alternatives as a continuous hold. A focus loss
breaks continuity. A mapping change suppresses a newly assigned control that
was already down at the last tick until it releases.

EngineCore owns the bounded, device-independent [action stream](../input-actions.md).
Both a Client mapping and a headless producer supply named changes. A separate
hold operation represents a level after a paused interval without synthesizing
a press. Keep immutable per-tick observations suitable for recording. The
catalog is canonical by name, so declaration order and later physical binding
changes cannot alter playback. The tick number, starting held levels and
catalog must match before replay advances.

The host still owns scheduling. Local action values have no authority over
server time, character state or reward decisions. A live host must submit
validated intents under [ADR 0007](0007-mmorpg-architecture.md).

## Compatibility

The C++ APIs are additive. The existing raw input and frame contracts,
source and cooked content, Lua version, authoring protocol and gameplay wire
are unchanged. No persistent recording or key configuration format is introduced.
Append `featureworld.input-actions` to the version 1 CPU catalog. It owns its
test recording. Existing SceneRunner input arguments retain their meaning.
