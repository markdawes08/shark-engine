# Character animation

M06b evaluates character poses and advances clip playback in EngineCore.
Create a shared immutable `CharacterAnimation` from a checked
`CharacterAsset`. Creation validates the asset, retains an owned copy and
prepares the rest pose. Independent `CharacterAnimator` instances can use
the same definition with their own playback and displayed pose. See
[Core API](../engine/core/include/shark/character_animation.hpp),
[Character assets](character-assets.md) and [ADR 0071](architecture/0071-character-animation.md).

## Pose evaluation

A `CharacterPose` contains these values in the asset's dense order.

| Value | Space and order |
| --- | --- |
| `locals` | Local translation, rotation and signed scale, one per node |
| `node_to_asset` | Parent matrix times local matrix in asset space, including non-joint ancestors and any resulting world shear |
| `skin_palettes` | One palette per skin in joint-slot order, with each matrix equal to its joint's `node_to_asset` times its inverse bind |

Inverse binds apply first. Mesh nodes can share the same skin palette even when
their node transforms differ. Place skinned geometry by applying the actor
transform once after skinning in asset space. Use `node_to_asset` when placing
rigid geometry and evaluating node attachments. The authored rest pose can
differ from the bind pose. See [glTF 2.0 skinning](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#skins).

## Sample a clip

`clip_duration` returns the latest key time across the selected clip's tracks.
`sample` takes the dense clip index, a finite nonnegative time in seconds and
either `clamp` or `loop`. Clamp includes the clip's last instant. Loop wraps
into the half-open interval from zero to the duration, with exact multiples
mapping to zero. A zero-duration clip always samples at zero.

Within each clip, tracks hold their first and last values outside their key
ranges. At an exact key timestamp, use that key. STEP holds the earlier key until
the next key. LINEAR interpolates translation and scale per component and uses
normalized shortest-arc quaternion interpolation for rotation. Channels without
tracks use their authored local rest values. See [glTF 2.0 animation](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#animations).

## Advance playback

An animator starts at rest. Pass a starting clip and time to `play`. A zero
transition duration publishes the destination pose immediately. For a positive
duration up to 3,600 seconds, check the starting destination pose and scale
signs before starting the fade. The displayed pose holds until the first
successful advance.

- When fading from a live clip, both clip clocks advance at one second per second.
- When fading from rest or interrupting a fade, the source holds the current
  displayed pose while the destination advances.
- An interior fade blends local translations and same-sign scales linearly, and
  local rotations along the shortest arc. Pose evaluation then composes the full
  hierarchy and palettes. A scale sign mismatch rejects an interior blend.
- On or past the end of the fade, publish the destination at its advanced
  time. `playback` reports the current clip and resolved phase, using the
  destination throughout a fade. `transitioning` reports an active fade.

Pass a finite nonnegative delta in seconds to `advance`. The animator checks
the complete pose before publishing it with the new clocks. Invalid requests
or a rejected pose preserve the displayed pose, clip phases and transition
progress. A successful immediate `play` can recover from a rejected fade step.
Serialize calls on each animator and copy `pose()` for an independently owned
observation. Clip transforms apply within the visual asset. Actor displacement
and gameplay effects remain under their existing gameplay owners. EngineClient
consumes the animator's pose through the [character viewport overload](character-rendering.md).
For gameplay-driven loops, [character motion](character-motion.md) maps
authoritative ticks and movement to clips on this same rig.
