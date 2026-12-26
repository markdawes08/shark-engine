# Requirement and API coverage

[requirements.json](requirements.json) is the versioned source for assignment
order, acceptance criteria, implementation mappings and PASS/FAIL/NOT_RUN status.
The ignored local roadmap is optional context, never a build or CI dependency.
The [testing policy](../testing-policy.md) controls verification selection and
evidence effort; historical full-profile counts are not recurring run lists.

## Current state

[M07a](../handoffs/M07a-wayfarer-catalog.md) adds [Wayfarer item and quest authoring](../wayfarer-catalog.md)
through the Editor and SharkAuthor. The sample project has two named scene
entities, three items and a quest. [M07b](../handoffs/M07b-wayfarer-entry.md)
adds [authenticated character selection and reconnect](../wayfarer-entry.md)
on a prepared regional world. [M07c](../handoffs/M07c-wayfarer-inventory.md)
adds [durable character inventory](../wayfarer-inventory.md) with trusted grants,
split and merge, plus schema 5 migration and retry coverage.
[M07d](../handoffs/M07d-wayfarer-equipment.md) adds [equipment](../wayfarer-equipment.md),
server combat power and replicated weapon and armor choices.
[M07e](../handoffs/M07e-wayfarer-quests.md) connects [NPC combat and quests](../wayfarer-quests.md)
to durable progress, one-time loot and reconnect recovery.
[M07f](../handoffs/M07f-wayfarer-trade.md) adds [two-player trade](../wayfarer-trade.md)
with revised offers, two approvals and atomic settlement through handoff.
[M07g](../handoffs/M07g-wayfarer-social.md) adds [party membership and chat](../wayfarer-social.md)
through the authenticated regional owner.
[M07h](../handoffs/M07h-wayfarer-hud.md) adds [connected HUD components](../wayfarer-connected-hud.md)
and a quest progress message. The local connected host also draws
[replica proxies](../wayfarer-connected-replicas.md) from authorized player
updates. Shared scene/world alignment, character rigs, player picking and actual
UI focus remain open. See the [replica handoff](../handoffs/M07h-connected-replicas.md).
Full REQ-M07 remains NOT_RUN pending the
[remaining checkpoints](../roadmap/reference-game-plan.md).

[24a](../handoffs/24a-audio-clips.md) adds client [WAV and Ogg Vorbis import](../audio-clips.md)
and device-free PCM reads. [24b](../handoffs/24b-offline-audio-mixer.md)
adds [offline mixing](../audio-mixer.md), bounded command delivery and voice
cleanup. [24c](../handoffs/24c-scene-audio.md) adds source and listener editing,
scene round trips and [spatial playback](../scene-audio.md).
[24d](../handoffs/24d-offline-audio-play.md) connects [client Lua and offline playback](../audio-play.md)
with packaged audio. [24e](../handoffs/24e-combat-audio.md) plays
[local sounds](../combat-audio.md) for committed combat outcomes across
regional handoffs. [24f](../handoffs/24f-audio-output.md) connects
[Windows playback](../audio-output.md) and checks endpoint recovery.
[24g](../handoffs/24g-audio-acceptance.md) adds the
[FeatureWorld beacon](../audio-acceptance.md), terminal example, repeated
play and relocated package checks. The listener did not hear the 24f repeat.
Full REQ-24 stays NOT_RUN for
[paused listening and UI checks](../backlog.md#deferred-items).

[23a](../handoffs/23a-input-actions.md) adds [named actions](../input-actions.md)
and a FeatureWorld replay case. [23b](../handoffs/23b-play-input.md) connects
focused play and terminal input to client Lua. [23c](../handoffs/23c-client-script-packages.md)
packages client scripts for CPU inspection. [23d](../handoffs/23d-packaged-runtime-play.md)
runs them in Runtime and checks recorded input against Editor play.
[23e](../handoffs/23e-play-hud.md) adds shared [HUD values and text](../play-hud.md)
with packaged font notices. [23f](../handoffs/23f-input-hud-acceptance.md)
checks repeated play, terminal parity, live resizing and an isolated export
on both GPUs. Full REQ-23 stays NOT_RUN pending
[native controls and HUD interaction](../backlog.md#deferred-items).

[22a](../handoffs/22a-play-lifecycle.md) extends the existing physics preview
and terminal method with separate runtime revisions and verified cleanup.
[22b](../handoffs/22b-play-timing.md) shares the offline clock and tick
receipts. [22c](../handoffs/22c-play-controls.md) checks both adapters
against one control sequence. [22d](../handoffs/22d-play-acceptance.md) adds
saved-world retries, teardown and [connected isolation](../play-acceptance.md).
Full REQ-22 stays NOT_RUN pending [BL-22C-UI-01](../backlog.md#deferred-items).

M06g adds [shared character authoring](../character-authoring.md), saved
pose capture and the measured 32-actor profile. The [handoff](../handoffs/M06g-character-acceptance.md)
records the device results. Full REQ-M06 remains NOT_RUN pending native
interaction under [BL-M06G-UI-01](../backlog.md). The [LOD handoff](../handoffs/M06f-character-lod.md)
covers visibility, compatible lower meshes, pose reuse and frame budgets.

M06e connects replicated idle and locomotion to character playback, including
corrections, life changes, streaming and origin shifts.
See the [M06e handoff](../handoffs/M06e-character-motion.md).

M06d adds rig-bound bone sockets, visual equipment replacement and tint, with
CPU checks and a native equipment readback fixture.
See the [M06d handoff](../handoffs/M06d-character-appearance.md).

M06c connects bounded skin palettes and shared character geometry to the scene
viewport, with native readback and lifetime fixtures on both current GPUs.
See the [M06c handoff](../handoffs/M06c-character-rendering.md).

M06b covers CPU pose evaluation, joint palettes, clip sampling and crossfades
with numerical fixtures and a licensed rig reload. See the
[M06b handoff](../handoffs/M06b-character-animation.md).

M06a's [handoff](../handoffs/M06a-character-assets.md) records the
[character importer and Core storage](../character-assets.md), licensed fixture,
shared importer discovery and cache recovery. The feature mapping uses focused
parser, file, job, panel and process cases.

M05g's [handoff](../handoffs/M05g-connected-world-acceptance.md) connects saved
authored terrain to live child-process residency, native pursuit, lossless staged
frames and recovery with stable client/replica frames. The
[acceptance procedure](../seamless-world-acceptance.md) distinguishes sampled child
RSS, logical charges and verified-observation faults. Full REQ-M05 remains NOT_RUN
for deferred native World cells UI under the backlog amendment.

M05f's [handoff](../handoffs/M05f-process-region-execution.md) records real owned
Server children, native reconstruction, portable Lua value state, atomic island
writer batches, bounded actual-session routing and source/destination recovery.
The [process contract](../region-process-execution.md) keeps actual gateway owners
and original durable requests alive while moving the complete interacting island.
M05g extends its fixed-content/frame profile without splitting the interacting island.

M05e passes its selected current-machine gate. Its
[handoff](../handoffs/M05e-fenced-region-handoffs.md) records latest-tick cuts,
original queues/flights/worker context, retained native/Lua/session owners and
schema-4 transactional writer fencing. The [cut](../gameplay-transfer-cuts.md)
and [ownership](../regional-ownership.md) contracts remain applicable to M05f's
separate portable reconstruction and process routing/recovery.

M05d's [handoff](../handoffs/M05d-colocated-regions.md) connects co-located regional
ownership, overlapping interest, native player/NPC travel, targeted projectiles
and pending durable identity. [Cell authoring](../world-cell-authoring.md) adds
three shared human/terminal methods with digest-bound publication and typed
inspection. Native panel interaction remains deferred. The
[M05 checkpoints](../roadmap/seamless-world-plan.md) retain the later connected gates.

[M05c](../handoffs/M05c-world-traversal.md) records actual static terrain
collision, authored triangle navigation, resident pins and exact owner-bound
movement readiness. [M05b](../handoffs/M05b-world-cell-residency.md) retains
asynchronous input, original outcomes and bounded owner-thread residency.
[M05a](../handoffs/M05a-world-cell-foundation.md) retains local frames, static cell
content and exact authored preparation.

M04 and full REQ-M04 PASS under the [gameplay checkpoints](../roadmap/authoritative-gameplay-plan.md)
and declared current-machine functional profile.
[M04a](../handoffs/M04a-authoritative-movement.md) records authenticated sequenced
movement, native collision and committed corrections.
[M04b](../handoffs/M04b-client-movement.md) adds bounded prediction/reconciliation,
timed remote interpolation and authenticated second-client publication.
[M04c](../handoffs/M04c-authoritative-combat.md) adds current-pose combat,
bounded server Lua rules, cooldowns and checked death/respawn.
[M04d](../handoffs/M04d-gameplay-lifecycle.md) connects owned contacts/entity-script
lifetimes, state-preserving reconnect, presentation deduplication and original
durable-operation replay. [M04e](../handoffs/M04e-gameplay-acceptance.md) records
three separate-process semantic fault profiles, both clients' accepted health and
life observations, once-only effects and independent headless world continuity.

The [prefab checkpoints](../roadmap/prefab-plan.md)
record completed source values, shared instance commands, deferred runtime/Lua
mutation and Editor/terminal workflows. [21e](../handoffs/21e-prefab-acceptance.md)
records passing connected CPU and both-GPU lifetime acceptance. REQ-21 remains
NOT_RUN for deferred native Editor interaction. [20e](../handoffs/20e-physics-acceptance.md) records connected CPU
physics acceptance; REQ-20 retains its deferred native interactive evidence.

**19d and REQ-19 PASS under current-machine scope.** The
[handoff](../handoffs/19d-script-preview.md) records the shared client-presentation
preview, source editing, diagnostics and exact selected evidence. Packaged script
execution remains later work; server/physics gameplay integration follows M04.

**18e and full REQ-18 PASS under current-machine scope.** The
[handoff](../handoffs/18e-editor-physics-preview.md#intel-physics-and-full-req-18-closure-2026-11-01)
records both-GPU physics acceptance and exact reused evidence.
Full REQ-16 and REQ-17 remain NOT_RUN for their separate native omissions.
Composition, imported-project handoffs and reference gestures have both-GPU
evidence. Selected hierarchy/inspector and asset/job/console branches also pass;
actual connected UI acceptance remains partial for the unperformed cases.
Manual desktop testing is paused; the [backlog](../backlog.md) records remaining work.
The [shell contract](../editor-shell.md) and
[workspace contract](../editor-scene-workspace.md) cover shared project ownership,
dirty-state decisions, bounded hierarchy and revision-scoped selection, retained
entity edits, typed CPU viewport preparation and GUI scene composition. Their
feature mappings refer to the owning session/panel/adapter, CPU and native
fixtures; an unexecuted native fixture is not a GPU pass. The [inspector contract](../editor-inspector.md) adds entity/revision-bound
drafts, atomic component Apply and ticket-bound history through the same owner.
The [asset/console contract](../editor-assets-console.md) covers explicit inventory,
metadata tokens, job publication/acknowledgement and bounded diagnostics. Actual
bidirectional UI/terminal acceptance follows the
[connected procedure](../editor-acceptance.md) and
[editor checkpoints](../roadmap/editor-plan.md).
16e adds no component, terminal RPC method or FeatureWorld case; its test-only
process adapter is not a second public authoring host.
17a extends Core/Tools extraction with an optional validated display camera
before culling and maps the [navigation contract](../viewport-navigation.md)
to CPU geometry and headless routing fixtures. No source/protocol version,
component, command or FeatureWorld case is added.
17b maps the [manipulation contract](../transform-manipulation.md) to focused
math and retained-owner drag fixtures, including terminal-equivalent resulting
edits. Existing `set_transform` remains the semantic command; previews publish
nothing and one changed commit adds one undo group. 17c's
[gizmo contract](../viewport-gizmos.md) maps actual headless ImGui controls and
pointer gestures, Core subtree extraction and retained Tools preview validation
to focused fixtures. No new semantic command or FeatureWorld case is introduced.
The [input contract](../input-contracts.md) maps owned first mouse-edge positions,
ambiguous-cycle rejection and focus/capture/pending-frame boundaries to the
existing `shark.client.input` and `shark.client.frame` fixtures. Fast gizmo,
picking and navigation consumers use `shark.editor.gui-adapter`; literal
pre-capture motion and complete press/release cases retain one shared mutation
and undo owner. Mixed-button regressions also require raw gizmo cancellation
without a source/history mutation. These CPU mappings do not qualify actual
native gestures; the handoff records the separately executed native selection.
17d extends the existing process handoff fixture with independent transform and
saved-source expectations. Both GPUs now have actual reference gestures and
terminal/native saved-source returns. Both GPUs also passed compact affine/
reflected/sheared picking, Camera/reset, committed culling, rejected shear and
angle wrap; the recreated-entity freshness case ran once in primary Windows
Debug. Remaining held-preview/cancel/freshness/intermediate-scale and right/middle
navigation are tracked under the [viewport procedure](../viewport-acceptance.md);
full REQ-17 is not closed.

18a's [physics owner](../physics-world.md) has bounded real empty updates and
native-registration/lifetime coverage. 18b's [body contract](../physics-bodies.md)
adds native shapes/lifetimes, one component and a shared command through source,
history, exact retries, prepared compatibility and real terminal pipes. The
eighteenth FeatureWorld case exercises independent source/native expectations.
18c's [simulation contract](../physics-simulation.md) extends this same case with
prepared runtime gravity and unchanged authored source/history. CPU fixtures cover
admission/leases, all three pose modes, existing schedules, independent fixed-rate
oracles and interpolated extraction/picking rejection. No new component, command,
protocol format or terminal RPC method is added in 18c. 18d's
[contact contract](../physics-contacts.md) extends shared settings and prepared
version 3, safe active removal and bounded post-tick enter/exit delivery. The same
FeatureWorld case verifies prepared filtering/triggers with unchanged authoring.
Native editor/connected acceptance remains 18e in the
[physics checkpoints](../roadmap/physics-plan.md).
Full REQ-18 is PASS: native physics control/lifetime/body-setting handoffs and
required readbacks on both GPUs complement retained Core, server-profile,
source/history/retry, compatibility and sanitizer evidence. Common native
validation controls use primary Windows Debug selection under the testing policy;
they are not reported as fresh per-field/per-GPU repeats. Earlier 16/17 UI
omissions remain independently open.

**15e and full REQ-15 are complete under current-machine scope.** The
[public example](../../examples/terminal_authoring.py) creates a fresh project,
imports and modifies licensed glTF content, authors a scene, saves/reopens and
runs static integrity assertions. Configured capture/export consume the current
retained owner. The [15e handoff](../handoffs/15e-terminal-acceptance.md) records
selected Windows/WSL/CPU sanitizer checks, actual validated captures on both GPUs
and isolated package results separately. The tools-only host also exports without
GUI/device libraries. CPU checks do not qualify device execution or deployment.
Existing focused rejection and
lifetime cases retain their evidence under the
[terminal checkpoints](../roadmap/terminal-authoring-plan.md). Full
[REQ-14](../handoffs/14c-isolated-export-acceptance.md),
[REQ-13](../handoffs/13e-runtime-scenes.md) and [REQ-12](../handoffs/12e-gltf-qualification.md)
remain complete under current-machine scope and approved amendments.

[FeatureWorld](../featureworld.md) has 25 native cases and four baseline entity
IDs. The [qualification fixture](../featureworld-qualification.md) checks
component, command and Lua mappings against the executable catalog. External
fixtures cover connected gameplay, terminal processes, GPU work and exports.

The current qualification profile is the Windows PC and retained WSL environment
under [ADR 0010](../architecture/0010-current-machine-scope.md). Historical unsupported
hardware rows remain NOT_RUN, not retroactive passes. The user's
[nonblocking backlog](../backlog.md) preserves the sequencing exception for remaining
05c work and full REQ-05's NOT_RUN status.

## Maintain the manifest

Schema 3 retains assignments 00-35 and inserts M01-M10 in the explicit
`assignment_order`. Preserve prerequisite ordering and every owner. MMO and
human/agent requirements have executable owners through the versioned
[MMORPG](../roadmap/mmorpg-plan.md) and [human/agent](../roadmap/human-agent-plan.md)
plans. A future assignment must remain NOT_RUN.

Each requirement records a stable ID, owner, acceptance criteria and
`planned_fixture`. Planned fixtures describe future evidence; their names do not
prove implementation or qualify a requirement. Verification needs a meaningful
reason and actual evidence scoped to the active qualification profile.

Each `implemented_surface` feature/component/command/Lua entry identifies:

- A unique stable ID/name and existing owning requirement IDs.
- Actual registered test IDs and test-source paths.
- Executable FeatureWorld cases, or justified external fixture paths/reasons.
- Supported behavior, including deliberate limits and unavailable capabilities.

Do not register placeholders or duplicate capabilities to increase counts. A
mapping is not a test pass. When a public surface grows, update its real behavior,
independent expected state, case discovery and manifest together. Preserve earlier
workloads, seeds, timeouts and failure cases.

The additive `featureworld` catalog records the saved project/scene, native case
source and case IDs. `featureworld_cases` references those IDs; an explicit
`external_fixture_reason` justifies isolated network, storage, platform or GPU
work. `shark.tools.featureworld-process` independently compares native discovery,
resolves mappings and executes saved cases. Scene assertions cannot replace those
isolated boundaries or establish GPU rendering correctness.

## Validation and evidence

Run relevant documentation checks from the repository root:

```text
python tools/validate_contract.py
```

Use `--self-test` when changing validator behavior. It rejects unsupported schemas,
duplicate/malformed IDs, missing owners/criteria, invalid ordering, unsupported
future PASS claims, bad mapping references and broken Markdown links. The
current-machine graphics PASS also retains both exact pinned 02d receipts and its
scope reference. This is structural validation, not engine/platform/GPU or
natural-language completeness qualification.

Record selected runs with commands, profiles, results and logs under the testing
policy. Distinguish full affected-subsystem inventories, selections, repeats and
unchanged historical evidence; profile totals are not unique test counts. Preserve
failed attempts and their resolution. Update required machine-readable records
when consumed by tools, but do not add another receipt/freeze framework for ordinary
edits. Keep existing receipt bytes and pins unchanged.

## Completed-owner records

These links retain detailed behavior, limits, commands and historical evidence
without copying checkpoint chronologies into every guidance document. The manifest
remains authoritative for individual requirement status.

| Owner | Contract / final handoff |
| --- | --- |
| 21c runtime/Lua prefab mutation (partial REQ-21) | [Runtime contract](../runtime-spawning.md), [handoff](../handoffs/21c-runtime-spawning.md) |
| 21b authored prefab instances (partial REQ-21) | [Instance contract](../prefab-instances.md), [handoff](../handoffs/21b-prefab-instances.md) |
| 21a prefab source assets (partial REQ-21) | [Prefab contract](../prefab-assets.md), [checkpoints](../roadmap/prefab-plan.md), [handoff](../handoffs/21a-prefab-assets.md) |
| 00 architecture | [Decisions](../architecture/README.md), [handoff](../handoffs/00-architecture-contract.md) |
| 01 build foundation | [CI](../ci.md), [hosted gate](../handoffs/01-ci-verification.md) |
| M01 headless split | [Target boundaries](../architecture/0001-targets-and-boundaries.md), [hosted gate](../handoffs/M01-ci-verification.md) |
| 02 graphics feasibility | [Probe](../graphics-probe.md), [scope handoff](../handoffs/current-machine-scope-amendment.md) |
| 03 Core | [Core](../core-contracts.md), [time/work handoff](../handoffs/03c-time-and-work.md) |
| 04 input/frame loop | [Frame loop](../frame-loop.md), [handoff](../handoffs/04c-frame-loop.md) |
| 05 device/presentation | [Presentation](../presentation-lifecycle.md), [05b handoff](../handoffs/05b-presentation-lifecycle.md), [remaining backlog](../backlog.md) |
| 06 shaders/resources | [GPU resources](../gpu-resources.md), [handoff](../handoffs/06c-window-distribution.md) |
| 07 scenes | [Inspection](../scene-inspection.md), [handoff](../handoffs/07c-schema-inspection.md) |
| M02 networking | [Qualification](../network-qualification.md), [handoff](../handoffs/M02e-integrated-qualification.md) |
| 08 source persistence | [Source/file contract](../project-files.md), [handoff](../handoffs/08d-integrated-qualification.md) |
| M03 durable state | [Qualification](../durable-qualification.md), [handoff](../handoffs/M03f-integrated-qualification.md) |
| 09 authoring | [Qualification](../authoring-qualification.md), [handoff](../handoffs/09e-integrated-qualification.md) |
| 10 FeatureWorld | [Qualification](../featureworld-qualification.md), [handoff](../handoffs/10d-integrated-qualification.md) |
| 11 assets | [Qualification](../asset-qualification.md), [handoff](../handoffs/11d-asset-qualification.md) |
| 12 static glTF | [Qualification](../gltf-qualification.md), [handoff](../handoffs/12e-gltf-qualification.md) |
| 13a components (partial REQ-13) | [Component contract](../render-components.md), [handoff](../handoffs/13a-render-components.md) |
| 13b prepared content (partial REQ-13) | [Prepared content](../prepared-content.md), [handoff](../handoffs/13b-prepared-content.md) |
| 13c scene extraction (partial REQ-13) | [Extraction](../scene-rendering.md), [handoff](../handoffs/13c-scene-extraction.md) |
| 13d offscreen rendering (partial REQ-13) | [Viewport](../scene-viewport.md), [handoff](../handoffs/13d-offscreen-scene-viewport.md) |
| 13 scene rendering | [Runtime scenes](../runtime-scenes.md), [final handoff](../handoffs/13e-runtime-scenes.md) |
| 14a export content (partial REQ-14) | [Client export](../client-export.md), [handoff](../handoffs/14a-client-export-content.md) |
| 14b/14c standalone export (full REQ-14) | [Standalone export](../standalone-export.md), [isolated acceptance handoff](../handoffs/14c-isolated-export-acceptance.md) |
| 15a terminal foundation (partial REQ-15) | [Protocol](../authoring-protocol.md), [handoff](../handoffs/15a-terminal-protocol.md) |
| 15b terminal editing (partial REQ-15) | [Protocol](../authoring-protocol.md), [handoff](../handoffs/15b-terminal-editing.md) |
| 15c terminal imports/jobs (partial REQ-15) | [Protocol](../authoring-protocol.md), [handoff](../handoffs/15c-terminal-imports.md) |
| 15d terminal run/export/capture (partial REQ-15) | [Protocol](../authoring-protocol.md), [handoff](../handoffs/15d-terminal-execution.md) |
| 15e connected terminal workflow (full REQ-15) | [Public example](../../examples/terminal_authoring.py), [handoff](../handoffs/15e-terminal-acceptance.md) |
| 16a editor shell (partial REQ-16, remaining desktop acceptance deferred) | [Shell contract](../editor-shell.md), [handoff](../handoffs/16a-editor-shell.md) |
| 16b scene workspace (partial REQ-16, desktop acceptance deferred) | [Workspace contract](../editor-scene-workspace.md), [handoff](../handoffs/16b-editor-scene-workspace.md) |
