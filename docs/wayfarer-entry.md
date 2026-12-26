# Wayfarer character entry

[M07b](roadmap/reference-game-plan.md) connects one player to an existing
persistent [regional world](region-world.md). The host prepares the live
Scene entity, movement body, resident traversal and durable regional writer.
A roster may include an owned character whose world is still unavailable.
Entry does not create accounts, load a new world or claim a writer.

## Connection and selection

Use [EntryClient](../games/wayfarer/include/shark/wayfarer/entry_client.hpp)
and one [EntryServer](../games/wayfarer/server/include/shark/wayfarer/entry_server.hpp)
per accepted connection on their creating threads. The server borrows the
same CharacterAuthority, RegionWorld and optional ScriptRuntime as the tick
host. Keep polling the real [mutual TLS transports](network-transport.md)
and running the simulation while the player chooses. Each `receive` call
handles at most one frame.

1. Call `begin(transport, account)` on a ready client. Its owned `snapshot()`
   moves from `disconnected` to `listing`. The server checks the certificate
   and account using [account admission](durable-characters.md). It returns
   up to eight character IDs and names in ascending ID order. An empty list
   is valid. Entity IDs, writers and saved positions remain private.
2. In `selecting`, call `select(transport, character)` with a listed ID.
   The client shows `entering` only after queue admission. The server rechecks
   the connection, request, account, membership revision and chosen ID.
   Creation advances the revision. A name change appears on the next list
   after the committed save reaches the owner, including a fenced delivery.
   Listing, rechecking and login share the usual authentication limits.
3. The server resolves the entity and checks the settled writer, live world
   and traversable footprint. A first bind requires the supported native
   movement body and initial region. The retained account can only resume
   the exact detached character. An attached actor, including a dead one,
   cannot be displaced. A frozen transfer or outstanding ownership control
   must resolve first.
4. Login and ready command 1 run through the existing [session owner](network-sessions.md).
   The server binds or reconnects, verifies the writer and queues one
   visibility-filtered combat baseline. Only an `entered` server report
   supplies a grant for gameplay. Continue with session command 2.
5. A matching reply moves the client to `in_world`. Create a new CombatClient
   and, if movement exists, MovementPredictor from the snapshot. Continue
   consuming gameplay frames through their normal owners. EntryClient checks
   connectivity without draining those frames. The baseline stays an initial
   observation. Later ticks own the current HUD values.

## Recovery

A rejected account or stale selection yields `rejected`. Unavailable world
state, a faulted authority or uncertain entry yields `recovering`. Replies
carry no internal error details. The host inspects `report()` for any error
and reconnect effects. Treat a transport or framing failure as terminal.
If publication fails after login, the server attempts to revoke the new session
and retains the regional actor and writer. A queued reply can still be lost.

On loss, close and omit the old transport from the next regional tick.
After detach, an old connection cannot reattach by reappearing in the inventory.
Discard the old presentation owners. `disconnect()` forgets the local snapshot.
It does not send logout or close a socket. For orderly logout use the existing
session request first. Begin again on a newer authenticated connection and
select the character anew. Ignore other transports. A mismatched reply on the
current connection clears the snapshot and requires recovery.

Reconnect replaces the session, grant and gameplay streams. Health, cooldown,
last living pose, death and respawn deadline stay with the retained actor.
A dead character returns without movement. Prior inputs and effects are never
replayed. This covers connection loss while the island lives. Process or storage
recovery follows its own [ownership rules](regional-ownership.md).

## Entry payload v1

[Codec](../games/wayfarer/include/shark/wayfarer/entry_wire.hpp) integers
are big-endian. Each payload starts with version 1 (u16), kind (u8), zero
(u8) and a 16-byte UUIDv4 exchange ID. The client creates one ID for both
steps. The outer kind is 13 for requests and 14 for replies.

| Kind | Fields after the 20-byte prefix | Total bytes |
| --- | --- | --- |
| 1 roster | Account ID | 36 |
| 2 enter | Roster revision (u64), existing Login request | 64 |
| 3 choices | Account ID, revision (u64), count (u8), then character ID, name byte count (u16) and UTF-8 bytes per row | 45 to 2,237 |
| 4 entered | Accepted session reply (70 bytes), canonical combat v1 state | At most 2,237 |
| 5 rejected, 6 recovering | None | 20 |

Revisions range from 1 through INT64_MAX. Character IDs must be unique.
Names use Core validation and the 256-byte limit. The active, ready session
has sequence 1 and matches the combat session and ownership epoch. No prior
outcomes or acknowledged movement inputs are allowed. The decoder requires
the exact payload length. See [ADR 0091](architecture/0091-wayfarer-entry.md).
