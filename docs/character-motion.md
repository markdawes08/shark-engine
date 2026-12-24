# Replicated character motion

M06e connects [regional gameplay](region-world.md) and
[client movement](client-movement.md) to [character animation](character-animation.md).
The same EngineCore [C++ interface](../engine/core/include/shark/net/character_motion.hpp)
works for a viewport host or a headless client. [ADR 0074](architecture/0074-character-motion.md)
records the protocol and playback choices.

## Server observations

`net::movement_animation` takes a completed simulation tick and the checked
linear velocity. Horizontal speed of at least 0.003 m/s selects locomotion.
This is half the smallest nonzero axial player input at full precision.
Smaller speeds select idle. Vertical motion and minor resting jitter do not
switch the clip. Tick zero is valid.

RegionWorld reads the live native player or NPC body after contact handling.
RegionGateway uses the corresponding body and tick in its last complete
checkpoint. A requested direction alone cannot start locomotion. Blocked
streaming, correction, pursuit and origin changes need no clip-specific
messages. The gateway keeps the original client coordinate frame.

An optional `InterestEntry::animation` pairs public motion and tick with a
private player life. The existing [interest policy](network-interest.md)
controls selection. The server retains the replica ID for a checked handle
with unchanged life and animation presence. A new life gets a fresh ID even
if the observer missed both death and respawn between publications. Absent
players leave through ordinary despawn. NPCs use their checked entity identity.
Changing region ownership or simulation origin alone preserves the binding.

At each eligible publication a newer tick changes every selected animated
row, including idle actors. Each row carries its complete pose and state.
The normal cadence, pending ACK and byte limits still apply. See
[replication wire limits](network-replication.md#animated-updates) for mixed
payloads and peer compatibility.

## Sampling and display

Prepare one immutable rig and choose two valid clip indices in that rig as
`net::CharacterMotionClips{idle, locomotion}`. Create a separate
`net::CharacterMotionPlayer` per displayed binding. Serialize its calls.

* For a remote character, use `for_replica(rig, clips, stream, actor)`.
  Call `ReplicaClient::sample` once for the chosen display time and pass that
  snapshot to every remote player's `sample(frame)`. Placement uses the full
  affine replica transform. Foreign streams and older revisions reject.
  Discarding the baseline hides the character and prevents redisplay from a
  retained copy of that same revision. Use a new player for a new ID.
* For a living local character, use `for_player(rig, clips, combat)`, then
  `sample(combat, movement)` with the matching CombatClient and MovementPredictor.
  The newest committed correction from either source wins. Conflicting
  observations at the same tick, regression, or a different session, epoch,
  combat stream, life or movement stream reject. Prediction replay has no
  effect. The movement correction supplies position only for placement, so
  the basis is identity. Observed death ends this binding. Bind again on respawn.

Both calls return `Result<std::optional<math::Mat4>>`. On successful absence
omit the entire actor and its attachments. On success with a placement, use it
and `&player.animator()` together in the same
[viewport request](character-rendering.md). Any [appearance](character-appearance.md)
must reference the exact same rig. Handle errors before drawing a new sample.

For [character LOD](character-lod.md), use the corresponding `observe`
overload. It performs the same binding and life checks and returns optional
`CharacterMotionSample` with placement and absolute loop playback. It updates
the observation watermark without evaluating the rig. The view owns the
displayed pose in this path. The motion player's own animator stays at its
last successful `sample` or rest pose.

Loop time comes from the absolute completed tick at 20 Hz. During successful
remote pose interpolation the earlier motion holds until the later anchor.
The fractional tick offset uses the same interpolation weight and the two
server ticks. At endpoints the offset is zero. Missing brackets for a new
actor or an unblendable affine pair use the complete current observation.
The bounded cache keeps current topology and never retimes duplicates.

Sampling seeks directly into the chosen loop. State changes cut immediately,
zero-duration clips hold at zero and repeated draws do not advance time.
Dividing ticks into whole seconds and a remainder before conversion preserves
subsecond steps at large tick values. Root animation and socket offsets stay
inside the visual asset. Playback has no Scene mutation, combat callback,
movement submission, effect delivery or durable reward path.
