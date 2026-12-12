# ADR 0071. CPU character poses and playback

Accepted 2026-12-12 for M06b. Continues the character asset profile and uses the
existing transform conventions. See [ADR 0070](0070-character-assets.md) and
[ADR 0005](0005-simulation-and-rendering.md).

## Decision

Validate and share one owned character asset and rest pose. Keep each animator's
playback clocks and displayed pose in its own value. Hosts supply elapsed time.
Build a candidate from at most two clips or from a frozen pose and one clip.
Blend local TRS before composing matrices in parent-first order. Validate the
complete hierarchy and skin palettes before publishing a new pose and clocks.
An interrupted fade uses the last displayed pose as its frozen source. Reject
opposite scale signs for an interior blend so the scale stays invertible.

Publish palettes in asset space as `joint_to_asset * inverse_bind`. Skinned
meshes use these matrices directly, with the actor transform applied once
after deformation. Keep full node matrices for rigid meshes and attachment
placement. This also preserves animation on non-joint ancestors and permits
one palette per skin across mesh instances. See the
[glTF 2.0 joint hierarchy](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#joint-hierarchy).

## Compatibility

Existing v1 character assets load directly and keep their original keys and
palette order. Playback is an in-memory Core API. M06c consumes its poses for
GPU skinning. M06e integrates replicated semantic state while gameplay retains
movement and combat authority. See [Character animation](../character-animation.md).
