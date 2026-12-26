# ADR 0096. Wayfarer party and chat

Accepted 2026-12-26 for [M07g](../roadmap/reference-game-plan.md).

## Decision

The Wayfarer server owns small in-memory parties alongside the retained
regional world. A current leader invites an authenticated player, who must
accept through their own current session. The character's party membership
survives reconnect and a co-located handoff. Invitations do not survive a
change of session or combat life. A disconnected member remains until an
explicit host cleanup or a subsequent player action removes the party.

Chat uses bounded server-side queues and a per-account rate limit. The sender
and recipient must both be current party members. Delivery checks current
sessions and party state again. An expired or stale message cannot grant
visibility to a replacement session or former member.

## Consequences

Party and chat state is temporary. The retained game host must outlive the
regional cut and close before its borrowed owners. Process replacement does
not restore parties or queued messages. The initial game service is exposed
through server APIs. Player wire and graphical controls follow in M07i.
