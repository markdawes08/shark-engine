# ADR 0074. Replicated character motion

Accepted 2026-12-24 for M06e. Extends
[replication](0013-authoritative-replication.md),
[movement presentation](0060-client-movement-presentation.md) and
[character animation](0071-character-animation.md).

## Decision

Publish idle or locomotion and the completed physics tick with the authorized
pose. Use committed horizontal velocity for players and NPCs. Retain the
player life privately in the server's handle mapping so a respawn between
observations still replaces the old replica. Keep the gateway client frame
and current interest, admission and recovery owners.

Use replication update payload v2 when motion is present. Preserve v1 for
pose-only traffic and controls. Pose and motion enter the same bounded
client history atomically. Use the same interpolation anchors and clamp
policy for both. Derive local playback from authoritative movement and
combat corrections. Keep clip selection, visual root movement, attachments
and bone evaluation local to each client's rig.

## Consequences

Absolute tick phase survives coalescing, repeat samples, origin shifts and
process transfer without accumulating clock drift. Actors using the same
clip share its phase. This profile has immediate state changes and hides
dead actors. It supplies no attack or death clips and dispatches no events.

Animated rows cost nine extra bytes and refresh on tick changes even when
idle. A full 32-actor replacement fits the existing payload ceiling and
default burst. Older v1-only peers reject animated updates. Deploy matching
peers for regional play. Worker images, durable records, authored assets and
the outer transport version are unchanged.

See the [motion contract](../character-motion.md) and
[wire layout](../network-replication.md#animated-updates).
