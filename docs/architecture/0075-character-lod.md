# ADR 0075. Character visibility and level of detail

Accepted 2026-12-24 for M06f. Extends [viewport rendering](0072-character-rendering.md),
[appearance](0073-character-appearance.md) and [motion](0074-character-motion.md).

## Decision

Use one EngineClient owner per view. Read absolute motion and current placement
from Core before deciding whether to evaluate the skeleton. Reuse a distant
pose briefly and always use the same pose for sockets and skinning. Apply
priority before resource admission. A visible gameplay actor must survive
or the host receives an error. Only explicitly decorative actors can be
omitted for size or resource pressure.

Select between a resident rig and an optional compatible triangle fan
reduction. Check topology once and projected error against the displayed
pose each frame. Use hysteresis and keep full detail around clip boundaries.
Charge the real shared geometry, per-draw work and palettes in the existing
viewport packer. Publish complete requests and pose history together.
[Policy and limits](../character-lod.md)

## Consequences

The projected check costs bounded CPU work on the source geometry. It can
reduce submitted indices without guaranteeing a frame-time improvement.
The first profile requires explicit geometry pairs and absolute clip phases.
Arbitrary decimation and automatic crossfade simplification remain outside
this profile. Existing direct animator draws and static rendering stay available.

This adds optional in-memory C++ APIs. Rebuild consumers of the viewport
structs. Character v1 bytes, network updates, shaders, native frame ownership
and saved formats stay unchanged. M06g owns shared authoring and
[measured crowd acceptance](../roadmap/character-animation-plan.md#crowd-acceptance-profile).
