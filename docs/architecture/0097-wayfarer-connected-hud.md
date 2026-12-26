# ADR 0097. Wayfarer connected HUD

Accepted 2026-12-26 for [M07h](../roadmap/reference-game-plan.md).

## Decision

Keep a HUD state owner beside the existing entry, combat and movement client
owners. It observes committed combat state and separately labels movement
prediction, pending actions and recovery. A HUD instance binds one accepted
session and combat life. It keeps its last confirmed display during recovery.
A new binding requires a new HUD owner.

Expose quest progress to the owning session through a bounded server message.
The trusted host publishes a ready, drained inventory inspection after
checking the actual current regional player. The frame carries the session,
epoch, combat stream, life and inventory revision. A client host passes frames
received from its verified server connection to its gameplay demultiplexer.
The HUD rejects foreign bindings and conflicting or older observations.
A client pump routes combat and quest frames and returns unrelated frames
to the host. It retains the original error and effects after a partial update.

The client viewport adapter appends one depth-free overlay using the existing
Shark Five glyphs and viewport budgets. The adapter stays in a client-only
target. The authoritative simulation and HUD input focus remain separate.

## Scope

The local Wayfarer development server and connected client exercise these
components in separate processes. The client currently renders a prepared
static scene and supports keyboard cycling through confirmed targets.
Dynamic replicas and actual UI focus integration remain open in M07h.
Party, inventory and chat controls
follow in M07i. The player wire adds
message kind 16 with a separately versioned quest payload. Existing wire
kinds and payloads remain unchanged. Older clients reject the new kind, so
hosts must send it only to clients that support it. Capability negotiation
is not yet provided.
