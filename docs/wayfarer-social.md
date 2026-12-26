# Wayfarer party and chat

The Wayfarer server keeps parties and chat beside one persistent
[regional world](region-world.md). Both services run on their creating
thread and borrow the world and character authority. Chat also borrows
the party service. Close the chat service before its borrowed owners.

## Parties

A ready player creates a party with their current grant and TLS connection.
The host returns a party ID and revision. The current leader can invite one
other ready player at a time. The invitee accepts using their own live
session and the current party revision. A new invitation replaces the old
one. At most four characters can join a party, and the service holds at
most 16 parties.

Create, invite, accept and leave use the shared session command sequence.
Stale revisions and mismatched connections reject before admission. Views
and membership checks require live authorized participants. Leaving
advances the revision. When the leader leaves, the next member becomes
leader. The last departure closes the party.

Membership follows the character across reconnect and co-located region
handoff. Invitations bind to the target session and combat life, so the
leader must invite again after either changes. A disconnected member remains
in the party. The trusted host can explicitly forget an abandoned party.
Calls reject while the regional owner is frozen for handoff.

## Chat

Send one message to another current party member. Both actual connections
and grants are required. Text must be 1 to 256 bytes of valid UTF-8 without
control characters. A sender may submit four messages in five seconds.
Rate accounting follows the account across reconnect. The service holds at
most 64 messages and 32 active sender windows.

The host takes messages using the sender and recipient's current connections.
Delivery checks both sessions and the party ID and revision again. A session
change or any party revision change makes earlier messages unavailable.
Messages expire after 30 seconds. Queue and rate limit failures reject
without spending the sender's command sequence. The host owns delivery and
must not disclose an observed message to a different player.

Party membership and queued messages are in memory. A process restart
discards them. The current server API does not provide player wire messages
or UI. M07i supplies those controls. See
[ADR 0096](architecture/0096-wayfarer-social.md).
