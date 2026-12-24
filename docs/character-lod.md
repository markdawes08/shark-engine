# Character level of detail

Use [CharacterLodViewport](../engine/client/include/shark/client/character_lod.hpp)
for a view that selects character detail. Its `prepare` call returns an owned
[scene viewport request](character-rendering.md), per-actor decisions in input
order and work counters. The existing direct viewport path still accepts
already evaluated animators, including crossfades. [ADR 0075](architecture/0075-character-lod.md)
records the tradeoffs.

## Inputs and lifetime

Keep one serialized owner per view. Supply the extracted scene, the three
existing scene shaders, the current actor list, nondecreasing presentation
seconds and optional limits. Give every actor a unique nonzero instance
number for this view. Allocate a fresh one on life, session or replica change.
Only successful visible entries retain pose history. An empty frame clears
it. A new Scene instance or a different immutable rig prevents reuse.

Each actor supplies its resident source rig, current scene-local matrix,
optional absolute clip phase (absent means rest), borrowed appearance and
optional validated lower mesh. For [replicated motion](character-motion.md),
call `CharacterMotionPlayer::observe` with the same observations as `sample`.
Omit absent actors. Pass the returned placement and playback together.
Observation advances the binding checks but skips pose evaluation. Reuse the
owned observation if preparing the view fails. The view commits history only
after packing and validating an entire request. No LOD operation changes
gameplay, network interest, simulation time or storage.

## Visibility and priority

The policy inspects actual indexed geometry, including skinned motion, rigid
nodes and currently equipped items. It applies the full actor matrix and the
extracted camera with the render origin removed once. It culls only if all
points fall outside one homogeneous Vulkan clip plane beyond the float
rounding margin. Intersecting, uncertain and folded geometry stays at full
detail. Extent is the larger projected width or height in pixels, with the
larger viewport dimension reported for a partial or uncertain projection.

| Priority | Policy |
| --- | --- |
| `focused` | Full pose and mesh each frame. Use for the local player and current target. |
| `gameplay` (default) | Always admit visible actors, even below one pixel. Mesh and animation detail can decrease independently. |
| `decorative` | Omit below one pixel. Admit remaining actors after gameplay, in increasing instance order, while budgets allow. |

Within a priority, instance order determines draw order. A shortage for any
required visible actor fails the frame. Optional admissions stop at complete
actor boundaries for GPU work. A decision distinguishes outside, subpixel
and over-budget from visible. No occlusion query, gameplay distance cutoff or
cosmetic hide rule affects gameplay actors.

## Distance and error

| Profile | Reduce mesh at or below | Restore above | Allow pose hold at or below | Restore above |
| --- | ---: | ---: | ---: | ---: |
| Standard | 80 px | 96 px | 40 px | 48 px |
| Reduced | 120 px | 144 px | 60 px | 72 px |

The 20% gap avoids rapid switching at a distance boundary. The previous
displayed pose may be reused for less than 100 ms of both elapsed time and
clip phase. Placement updates every frame. Reevaluate on clip or playback
mode change, phase regression or wrap, a crossed STEP key, clamp endpoint,
new binding or promotion to focused. A held pose near a clip plane or
outside the hold band gets a fresh evaluation before any exclusion.
Equipment uses that same displayed pose, even during a hold. This is a
temporal error bound. Fast clips can still move appreciably in that interval.

[CharacterLodMesh::create](../engine/client/include/shark/client/character_lod_mesh.hpp)
binds two prepared rigs once. Keep nodes, skin order, inverse binds, mesh
bindings, primitive layout and materials identical. At least one primitive
must reduce. A changed primitive replaces each consecutive triangle fan
`(a,b,m) (b,c,m) (c,a,m)` with `(a,b,c)`. Preserve corner attributes and
influences exactly. Center color must match the average within `1e-5` per
channel. Reindexing is allowed, vertex growth is prohibited. The lower asset
supplies geometry and influences only. Sockets, palette and clips always
come from the original rig.

For each displayed fan, compare its deformed center to the mean of its
three deformed corners in homogeneous clip space. Divide the absolute
component difference plus the absolute W difference by the smallest W.
Scale X and Y by half the respective viewport dimensions. Require at most
**0.75 px** Euclidean displacement and **0.0005** normalized depth change
for every fan. Inside the frustum this bounds corresponding points across
each subtriangle because the homogeneous difference is linear in the center
weight. A degenerate or reversed projected subtriangle keeps the full mesh.
This geometric bound does not predict shading or visibility against a
different surface at nearly equal depth.

## Budgets and streaming

* Supply up to 64 candidates. Default to 32 visible, configurable from 1 to
  64. Inspection may visit at most 6,291,456 source indices including
  attachments and fresh evaluations after a hold. Excess work rejects.
* Limit retained displayed pose data to 8 MiB. Charge local transforms, node
  matrices and joint matrices. The previous frame can coexist with the
  candidate until publication. These logical bytes exclude container overhead,
  scratch poses, shared rigs and caller-owned requests.
* Default to 1,572,864 submitted indices, bounded above by the viewport's
  3,145,728. Limit total buffer uploads to 8 MiB. Both include static geometry.
  Charge 28 bytes per unique vertex, another 24 for every vertex in a skinned
  frame, 4 per unique index, 64 per palette matrix and 80 per draw. The
  existing viewport caps on draws, unique geometry, skins and joints still
  apply. The packer charges each distinct primitive once and each draw in
  full. Full and reduced variants can coexist.
* Resolve immutable leases before preparation. There is no file I/O or wait
  for a missing variant in the frame call. Pass an empty mesh while loading
  or after eviction and keep the source resident. An incompatible candidate
  rejects at creation. Install only a successful pair for the exact source.
  Already packed requests own their data through normal GPU completion.

The [M06g crowd profile](roadmap/character-animation-plan.md#crowd-acceptance-profile)
sets separate measurement targets for runtime memory, streaming and frame time.
