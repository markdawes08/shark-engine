# Bone attachments and character appearance

`CharacterAppearance` holds a character's visual equipment and tint. It reads
the displayed pose from a `CharacterAnimator` that uses the same immutable
`CharacterAnimation` instance. Use it from the serialized caller of the
animator. Inventory, equipment ownership and gameplay effects belong to
gameplay services. [Wayfarer](wayfarer-equipment.md#replication-and-appearance)
maps replicated definition IDs to a complete local attachment set.
[Core appearance API](../engine/core/include/shark/character_appearance.hpp)

## Sockets and transforms

A socket is an attachment point on the rig with a nonzero numeric ID that the
caller supplies. Each appearance has up to 32 sockets. The ID identifies the
socket within that appearance. `CharacterSocket::source_node` identifies a
source glTF node that belongs to at least one skin's joint list. Creation resolves
that index to the prepared rig's dense node index. Multiple sockets may use the
same joint with different local transforms. Prepare a new appearance when
replacing the rig. [Character assets](character-assets.md)

Socket offsets and item offsets are local TRS values. The evaluator preserves
the complete affine matrices produced by the animated hierarchy, including
shear and reflection. With column vectors, the composition is
`node_to_asset * socket_local * item_local`. `socket_pose` returns the
socket-to-asset matrix from the displayed pose, including for an unoccupied
socket. [CPU pose contract](character-animation.md)

## Equipment and tint

An appearance starts at revision 1 with empty equipment and a neutral body
tint. Submit the complete desired set to `replace` with the current revision
of that appearance object. Each item selects one rigid prepared asset and mesh
index for an existing socket. Pass the `PreparedAssets` snapshot that should
supply the mesh leases. A successful replacement increments the appearance
revision once.
Use an empty set to detach all equipment or to update just the body tint on
an unequipped character.

Each socket can hold one item. The update checks the expected revision, rig
identity, slot uniqueness, asset and mesh index, finite transforms and the
composed item matrix at the displayed pose before applying the change. It
accepts finite linear RGBA multipliers in `[0, 1]`, with `(1, 1, 1, 1)`
as the neutral tint. Rejected changes preserve the equipment, tint and revision.
Body tint multiplies the existing base-color factor for the character's
skinned and embedded rigid primitives. Equipment uses its own multiplier.
[Prepared mesh assets](prepared-content.md)

`evaluate` reads the current pose on each call and returns attachment draws
in socket ID order. Returned values own their mesh leases and remain usable
after another equipment update or after releasing their source snapshot.
Evaluation returns one error if any composed transform is invalid at the
current pose. The appearance revision tracks equipment and tint changes.
Playback advances on the animator.

## Viewport integration

Supply the appearance as an optional input on `SceneViewportCharacter`.
The viewport applies the actor's origin-relative placement to the evaluated
attachment matrix and packs the item through the existing rigid draw path.
Draws of the same prepared primitive share one upload alongside the character
and static scene. Each submitted request owns its packed geometry, transforms
and factors.
Replacing equipment later affects newly packed requests.
[GPU character rendering](character-rendering.md)

This is a runtime presentation API. M06g connects saved appearance authoring
through the same human and terminal services. [M06 plan](roadmap/character-animation-plan.md)
