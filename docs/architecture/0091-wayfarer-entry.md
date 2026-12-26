# ADR 0091. Wayfarer character entry

Accepted on 2026-12-25 for [M07b](../roadmap/reference-game-plan.md).

## Decision

Use one authenticated connection for roster, selection and gameplay. Let the
existing [character authority](../durable-characters.md) check account ownership
and drive login and readiness. Resolve a selected character against the host's
prepared [regional world](../region-world.md) before login. A competing login
could otherwise evict the current player before discovering the character is
unavailable. Only explicit reconnect can restore a detached combat life.

The roster comes from the same bounded registry that the authority hydrates
on open and recovery. Mirror committed membership and names when the owner
publishes a result. A player can list characters during a pending save without
stalling a tick or seeing a speculative name. A retained ownership control
blocks entry for its character until the host takes the receipt.

## Boundaries and compatibility

Keep the [entry protocol and client](../wayfarer-entry.md) in SharkWayfarer.
SharkWayfarerServer adapts it to EngineStorage and the regional owner. Only
this server adapter can reach both game definitions and storage. Build the
reference module with Tools or Server tests. The standalone engine Server
target and package retain their existing dependency list.

The outer wire adds two directional message kinds. Older peers reject them
as unknown. Use matching peers for entry. Existing sessions, combat, movement,
database and authored source formats are unchanged. The correlation ID identifies
one exchange and cannot authorize gameplay or repeat a lost admission.
After a lost receipt, let the normal host tick detach the actor before starting
a fresh exchange. Never compensate by claiming another writer, reloading the
character over live state or replaying a reward.
