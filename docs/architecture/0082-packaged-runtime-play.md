# ADR 0082. Share offline simulation with packaged Runtime

Accepted 2026-12-25 for 23d. Extends [preview](0052-editor-script-preview.md),
[play lifecycle](0077-offline-play-lifecycle.md), [timing](0078-offline-play-timing.md),
[play input](0080-play-input.md) and [client script packages](0081-client-script-packages.md).

## Decision

Editor and Runtime need matching callback order, body creation, contacts
and teardown. Core's `OfflineSimulation` owns that sequence for one prepared
scene on its creating thread. It accepts captured client source snapshots.
Tools retains project access, authoring receipts and preview controls.
EngineClient owns the Runtime loader, physical bindings, window and graphics.
Each host schedules the same 60 Hz step and validates its own action stream.

Only the validated startup v2 bundle opts a package into simulation. This
preserves static presentation for existing packages, including scenes with
bodies and no enabled scripts. Loose scenes cannot supply the client source
closure. Inspection stays separate from execution so inspecting content never
initializes a VM. The [server authority boundary](0007-mmorpg-architecture.md)
is unchanged. Client scripts have the existing presentation profile.

## Consequences

A successful native step counts even if contact delivery then fails. Stop
releases scripts, physics and the scene in order and reports cleanup errors.
A callback fault ends the run. Hosts cannot retry a partially executed tick.

F5 constructs a separate generation and prepares its first viewport request
before installation. Rejected content leaves the active simulation intact.
The two generations briefly coexist. The current renderer replaces a changed
scene through its existing completion owner once per displayed frame, so
animated bodies can incur a drain and repack. The [Runtime contract](../runtime-scenes.md#packaged-play)
defines controls and observations. No new file format or Runtime dependency
on Editor or Tools is required.
