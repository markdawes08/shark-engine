# 0086. Scene audio and listener selection

Accepted 2026-12-25 for [24c](../roadmap/audio-plan.md).

## Decision

Keep inert [source and listener settings](../scene-audio.md) in Core.
Store stable clip IDs in source, prefab and prepared data. Use prepared
v5 only for scenes containing either component. Resolve prepared sounds in
Client. Reject unsupported Runtime and export paths until they own a complete
clip closure.

One client owner reads one revision of the Scene. It selects at most one
enabled listener and computes distance gains using the render origin and
composed transforms. A missing listener mutes spatial playback. Multiple
enabled listeners reject the update so iteration order cannot choose one.

Stage a whole frame of changes before publishing commands to the
[offline mixer](0085-offline-audio-mixer.md). Match voices by entity
generation and clip identity. A full pool can delay a replacement until
the consumer acknowledges a stop. No callback reads a Scene or retains
an entity pointer.

## Consequences

Hosts supply bindings and synchronize after changes. They must drain or
close playback before discarding the owner. Settings can survive edits,
history and reloads without persisting cursors or granting gameplay
authority. Editor and terminal use the same mutations and validation.
