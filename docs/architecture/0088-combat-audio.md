# 0088. Play local sounds from committed combat effects

Accepted 2026-12-25 for [24e](../roadmap/audio-plan.md). Extends
[gameplay lifecycles](0062-gameplay-lifecycles.md) and
[offline mixing](0085-offline-audio-mixer.md).

## Decision

Keep one CombatClient inside the optional [CombatAudio](../combat-audio.md)
adapter in EngineAudio. Submit local one-shots directly from the new
effects returned by a successful apply. The existing combat watermark
decides which outcomes are new. The adapter accepts verified replies and
keeps effect lists internal to the playback decision. Motion reads the
same combat owner. Both use the same rules for session and life changes.

Use a fixed local mapping for confirmed strike hits, projectile hits and
interactions. The protocol carries neither an impact pose nor an individual
result time. Use nonspatial sounds and present a late contiguous batch in
receipt order. Do not guess position or age from the current target or
movement correction. A gap or new baseline cannot replay old effects.

## Consequences

A failed voice admission is a local drop with a diagnostic. Preserve the
original committed update for other consumers. A new binding owns a fresh
mixer. Region changes that preserve the binding keep its mixer and watermark.
The callback consumes only existing mixer commands and PCM.

Existing CombatClient callers can continue without audio. EngineCore and
Server dependencies, player messages, transfer images, authored content,
Lua and package formats are unchanged. No data migration is required.
