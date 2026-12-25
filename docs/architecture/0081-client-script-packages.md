# ADR 0081. Package explicitly declared client scripts

Accepted 2026-12-25 for 23c. Extends [startup](0038-standalone-scene-export.md)
and [Script references](0050-script-components.md) under the existing
[format rules](0004-formats-and-identity.md) and [authority boundary](0007-mmorpg-architecture.md).

## Decision

A path accepted for [local preview](0052-editor-script-preview.md) says nothing
about permission to ship its contents. Require an adjacent project asset
sidecar declaring client audience, Lua API version, identity and attribution
for each enabled source. Reuse ProjectFiles, the project lock and the existing
notice inventory. An asset catalog alone cannot authorize shipment. If it
knows the ID or path it must agree with the captured sidecar. Recheck both
source and metadata revisions before granting publication.

The saved worker and retained authoring host derive the same closed set from
the prepared startup scene. Shared references cost one source record and
one runtime slot per enabled component. Disabled components keep their
references without pulling in code. No directory walk, transitive imports,
server scripts or new cache jobs.

[Startup v2](../standalone-export.md#client-scripts) binds a single client
bundle to the exact scene digest. Keep v1 for empty closures. The bundle
contains readable UTF-8 Lua text so it can move between supported hosts
without serializing native VM state or bytecode. Anyone with the package
can read that text. Ship only public client logic. Changing a Lua file
changes the bundle and descriptor even when the scene is unchanged.

## Consequences

The Python packager checks the inventory, version, identities, attribution
and notices. Client validates the exact enabled paths against the loaded Scene
and owns the snapshots. Logical paths never select additional files at load
time. Inspection neither compiles Lua nor proves a callback will run.
Runtime continues to refuse launch for any Script component until 23d.
Earlier v1 packages without enabled references remain readable. A v1
descriptor cannot silently drop an enabled dependency.
