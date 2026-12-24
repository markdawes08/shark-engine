# ADR 0073. Character sockets and visual equipment

Accepted 2026-12-12 for M06d. Extends the character pose and viewport
contracts. [ADR 0071](0071-character-animation.md) · [ADR 0072](0072-character-rendering.md)

## Decision

Resolve a bounded set of socket IDs against the source-node identities of
joints in one immutable character definition. Keep equipment and body tint in
a revisioned appearance value. A replacement validates the complete candidate
against the displayed pose and resolves rigid mesh leases through the caller's
prepared asset snapshot before publication.

Evaluate equipment against the same animator pose as the character draws.
Compose the animated node, socket and equipment transforms in double precision.
Apply actor placement and the render origin through viewport preparation. Use
the existing rigid draw path and its shared geometry and frame ownership.
Keep body and equipment tint independent.
[Appearance contract](../character-appearance.md)

## Compatibility

The additional viewport input is optional. A renderer can continue preparing
character draws directly from an animator. Existing prepared character and mesh
formats provide all data required by this runtime API. M06e owns replicated
animation semantics, M06g owns saved appearance authoring, and M07 owns
inventory and durable equipment transactions.
