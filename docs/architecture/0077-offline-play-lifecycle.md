# ADR 0077. Offline play session ownership

Accepted on 2026-12-24 for 22a. Extends [ADR 0049](0049-editor-physics-preview.md)
and [ADR 0052](0052-editor-script-preview.md).

## Decision

Keep one optional play session in the existing project preview service.
Build the candidate from a revision-checked capture of the in-memory
authored Scene, including unsaved edits. The session owns a separate
prepared Scene, frozen meshes, body inventory, PhysicsWorld and client
presentation Lua runtime. Check the runtime Scene identity, simulation
lease, body count and initialized scripts before publication. Recheck
source files, asset closure and script revisions. A failed start releases
the candidate and leaves the generation and prior receipts intact.

The project writer keeps authored edits, history and file revisions.
Saving during play uses that writer and its authored revision. Reject
metadata writes and world-cell publication during play, matching the human
controls. This closes two terminal paths that could publish project content
while the Editor had those operations disabled. Reads stay available.

## Discard and reconciliation

Previously Stop invoked Lua shutdown again through destruction and relied
on native destructors for the remaining cleanup. One discard path now
attempts each stage once in dependency order. Stop the scripts while the
Scene and physics are available, close physics, then close the runtime
Scene. Check each owner's closed state and remaining live resources before
releasing it. Continue through later stages if an earlier check fails.

An explicit Stop retains the final runtime revision, tick, logs, callback
diagnostics and cleanup outcomes as owned values before encoding the
reply. A lost reply can be rebuilt without invoking callbacks again.
Project close, EOF and failed start use the same cleanup order without
publishing a Stop receipt. Previously returned render snapshots keep their
own immutable geometry.

## Compatibility

[Protocol version 1](../physics-preview.md#terminal-operations) adds result
fields to the existing method. Runtime revisions are observations only.
The session UUID and operation sequence still fence work. The authored
revision guards Save and edits. No apply-back operation exists. Source,
prepared, gameplay and storage formats are unchanged. Offline play has
no Server command path. The [remaining checkpoints](../roadmap/play-mode-plan.md)
cover clock ownership, controls and connected acceptance.
