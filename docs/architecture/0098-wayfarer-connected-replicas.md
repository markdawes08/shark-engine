# ADR 0098. Connected Wayfarer replicas

Accepted 2026-12-26 for [M07h](../roadmap/reference-game-plan.md).

## Decision

The local development host publishes the existing session-authorized interest
stream. The connected client applies that stream to a `ReplicaClient`, sends
acknowledgements or resynchronization requests using the shared session
sequence, and samples its presentation history for the viewport. Loss of the
connection or baseline removes the corresponding proxies. Only the current
authorized replica set may supply display geometry.

The first connected display uses bounded, depth-tested box proxies appended to
the existing scene request before the HUD. They have no gameplay authority,
combat-target mapping or equipment/animation interpretation. The viewport
validates the whole candidate before publication.

## Scope and compatibility

This reuses existing replication frames and does not change their wire format.
The development server and a compatible connected client must be used together.
The scene package and the development world do not currently share a verified
world or coordinate-frame identity. Proxy placement therefore assumes their
numeric coordinates are aligned; it does not establish world alignment or a
seamless-world rendering contract. Actual character assets, player selection,
and interactive focus remain future work. See the
[replica contract](../wayfarer-connected-replicas.md).
