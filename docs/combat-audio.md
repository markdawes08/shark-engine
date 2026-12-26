# Sounds for replicated combat

[CombatAudio](../engine/audio/include/shark/client/combat_audio.hpp) plays
local confirmations for one player. The client chooses the sounds. The
server sends the same [combat outcomes](gameplay-lifecycle.md#presentation-and-original-durable-operations)
it already publishes. There is no audio message or device on Server.

## Choose sounds

Pass a `CombatSounds` value to `CombatAudio::create` with the ready session
and the verified initial combat state. Each entry holds a prepared
[`AudioSound`](audio-mixer.md) and a finite linear volume in [0, 1].
An empty entry is silent. All three play once, even for a clip with loop
points. They are nonspatial because the result contains no impact position.

| Local entry | Trigger |
| --- | --- |
| `strike_hit` | A strike that hit |
| `projectile_hit` | A projectile's confirmed hit, after flight |
| `interaction` | A successful interaction |

Blocked, denied, unavailable, cooldown and out-of-range outcomes remain
visible to other consumers. They do not trigger these sounds.

## Deliver replies

1. Route verified combat replies for this binding to `apply` on the creating
   thread. The host still checks the transport, including for a rejection
   that carries no session ID. Use the returned `combat` update for other
   effects and the read-only `combat()` cache for [motion](character-motion.md).
2. Only newly committed effects start sounds. Up to eight consecutive new
   outcomes in a late snapshot can play together. The protocol has no
   per-outcome timestamp. Exact duplicates are silent. Stale, conflicting
   and wrong-binding states fail before playback. Prediction, movement
   correction and animation sampling have no path to start a voice.
3. Rejections and missing history suspend new effects. Use `resynchronize`
   with an explicit verified baseline for this same binding. It skips old
   outcomes. A historical gap can remain visible after new effects resume.
   Existing voices finish normally during resynchronization.
4. Keep the owner across regional handoffs and worker recovery while the
   session, epoch, stream and life remain intact. For logout, reconnect
   or a new life, detach the old transport and audio consumer, close the
   old owner and construct a fresh one. Initial history is always silent.

## Playback and pressure

The returned `queued` and `dropped` counts cover mapped effects in that
update. The first failed admission also returns `first_error`. Combat has
already committed. For example, if only one voice is free for three hits,
the first starts and two drop. Repeating the reply cannot recover them.

One [mixer](audio-mixer.md) per binding accepts up to 32 voices and 128
commands. Each render consumes a FIFO snapshot. Concurrent playback and
submission can put adjacent starts in different blocks. The consumer
calls `render` with 1 through 2,048 interleaved stereo frames at 48 kHz.
Owner-side slot reuse releases completed buffers. Only rendering may run
concurrently. Join the consumer before closing or destroying the owner.
`close` discards queued and playing sounds, releases the bindings and
rejects further replies. A busy close can be retried.

The [focused tests](../tests/client_combat_audio_tests.cpp) check exact
samples and counts. The [seamless-world test](../tests/seamless_world_tests.cpp)
checks a shot across region transfer with real Server workers. These tests
render into memory. A client host can submit each successful render to
[Windows output](audio-output.md) once.
