# ADR 0076. Saved character presentation and offscreen crowd rendering

Accepted on 2026-12-24 for M06g.

## Decision

Keep one optional visual profile per glTF character in the versioned
[asset sidecar](../asset-identity.md). The existing importer descriptor
publishes its schema. Both front ends use the same metadata token, worker,
catalog and cache. Validate the shape on write and the clip, joint and
geometry bindings against the imported rig before cache publication.
Reject stale closures. An old valid artifact stays available for inspection.

[Character authoring](../character-authoring.md) prepares a single pose
for preview. Profile edits change the development key. The rig payload
and Core decoder stay at version 1. The price is a new explicit import
when changing a visual default. This avoids independent profile files
and accidental combinations of a new skeleton with an old socket binding.
The optional detail levels are deterministic triangle fans over the
imported corners. Retain the original as the lower mesh and apply the
[existing projection and visibility rules](0075-character-lod.md).
This is a bounded unlit authoring option. It cannot generate missing
artist detail or simplify arbitrary topology.

Keep renderer-dependent work in Client consumers. The Editor and
configured terminal capture pack the same owned request. CPU authoring
does not load a shader or device. A preview creates no Scene entity,
gameplay state, player inventory or standalone export entry.

## Offscreen lifetime

The first [crowd run](../handoffs/M06g-character-acceptance.md) showed
that rebuilding every resource for every synchronous submission missed
the fixed RTX target. Allow a single idle set of compatible shaders,
pipelines, bindings and buffers per offscreen target after proven
completion and successful readback. Check shader bytes, draw layout,
raster variants and capacities. Rewrite the current data on every draw.
The next submission owns the set exclusively. Retire it on a miss,
drain or close. Recording failure or uncertain completion never returns
storage to the idle set. Keep candidate target replacement atomic.
Window and GUI ownership remain independent. Batch buffer transitions
before writes and before drawing so a new constant or palette need not
restart rendering. A caller may donate the previous readback vectors for
the next complete copy. Every pixel and all result metadata are replaced.

## Evidence

Keep [the original workload and budgets](../roadmap/character-animation-plan.md#crowd-acceptance-profile).
Report device resource requirements separately from working set and
from opaque driver memory. Include readback in elapsed frame times.
These measurements cover two local devices and one small licensed rig.
