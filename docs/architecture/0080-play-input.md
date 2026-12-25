# ADR 0080. Input belongs to the play session

Accepted 2026-12-25 for 23b. Extends [named actions](0079-input-actions.md)
and [offline timing](0078-offline-play-timing.md).

## Decision

Keep the only gameplay clock in the retained [play session](../physics-preview.md).
Editor frames and terminal requests can arrive between two ticks. Sample
physical bindings on the Client side and send ordered named changes with
the existing operation. A separate input command would need its own ordering
and retry rules.

Stage each batch on a copy of the session stream before spending the operation
sequence. Fold it into one pending frame, bounded by the catalog size. Only
the first executed tick sees the accumulated edges. A catch-up tick sees the
resulting levels. On cancellation discard pending changes and release any
previously committed holds on the next tick. Keep input focus independent
of clock blocking so the user can watch play without controlling it.

Only a client fixed callback with an explicit action frame may read
`shark.input.action(name)`. Use that frame's tick for dispatch. Each lookup
copies four flags into Lua. Script code receives no control over the device,
play clock, Scene write leases or server. The host still owns admission of
online intents.

## Compatibility

Add optional fields to `scene.physics` and advertise `input_actions` in
discovery. Existing requests keep their clock behavior and get a default
catalog with all actions initially up. The original request, including
input order and field presence, remains the retry key within its scope.
Lua API v1 gains one read function. Hosts without an action frame keep
their existing fixed update entry points. No source, cooked data, recording
or network format changes.
