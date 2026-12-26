# Shark MMORPG execution plan and foundation assessment

**Testing amendment, 2026-10-27:** follow the [testing policy](../testing-policy.md)
for every future increment. It supersedes older matrix/frequency/evidence-process
requirements while preserving MMO behavior, acceptance workloads and historical
results. Broad qualification belongs at assignment closure or a relevant change
trigger; subchunks use affected verification.

Date: 2026-10-17. Baseline reviewed: `3fecfc3` on `main`, initially clean.
User direction: tune the engine for an MMORPG, with a **seamless open world**.
This is a planning amendment, not an implementation of multiplayer features.

This versioned plan and [ADR 0007](../architecture/0007-mmorpg-architecture.md)
supersede the original roadmap's exclusion of networking, skeletal animation and
world streaming. The ignored `AI_Game_Engine_Agent_Roadmap.txt` is updated locally
to point to the same amendment; a clean checkout uses this plan and the
[requirements manifest](../coverage/requirements.json). Original assignments
00-35 keep their identities and retained requirements. M01-M10 are mandatory
insertions, not optional work after the old release candidate.

The later [human/terminal-agent amendment](human-agent-plan.md) and
[ADR 0008](../architecture/0008-human-agent-authoring.md) strengthen shared
authoring requirements across these owners. Both human editor use and independent
terminal development are mandatory; assignment order and MMO authority stay intact.
The pre-M01 assessment below is historical; the later plan assesses `d9f53ef`.
The [current-machine decision](../architecture/0010-current-machine-scope.md)
supersedes the wider Windows/Linux qualification targets in the earlier
[platform decision](../architecture/0009-windows-linux-platform-scope.md).
Required work uses the available Windows PC: Windows clients/editor, the RTX
4070 Laptop and Intel UHD/Raptor Lake-S Mobile GPUs, and isolated Ubuntu server/CPU
tests inside existing WSL. Native Linux graphics, additional machines, cloud
services, paid accounts and new hardware are not prerequisites. Mac and checkpoint
02c remain outside scope.

The engine retains seamless travel, authoritative servers, persistent state and
equal human/terminal authoring. A local development release is the current
deliverable. Same-machine multiprocess tests exercise real boundaries; they do
not establish production scale, real WAN behavior or independent failure recovery.

Assignment 16 now follows the [human editor checkpoints](editor-plan.md). Its
initial [project shell](../editor-shell.md) uses the existing authoring owner;
it changes no live authority, global cell identity, persistence or LOCAL-MMO-1
workload. Scene panels and headless project handoff are implemented, while actual
UI acceptance remains NOT_RUN; the user resumed desktop testing on 2026-10-31
after 18e implementation under the [backlog](../backlog.md#desktop-ui-deferral).
Assignment 17 follows
the [viewport interaction checkpoints](viewport-interaction-plan.md); display-only
navigation keeps bounded local origins separate from global cell authority.

Assignment 18 follows the [physics checkpoints](physics-plan.md). Its private CPU
world starts with bounded empty updates and explicit owner/authority contracts;
18c now connects admitted populated simulation to existing offline/server
schedulers with one Scene writer and presentation-only interpolation. The
[simulation contract](../physics-simulation.md) preserves authored/runtime
separation; actual Server region loops retain their owning integration stages.
Single-precision native positions remain separate from global cell identity.

11a completes [persistent asset identity and metadata](../handoffs/11a-asset-identity.md)
under the current-machine scope. Its audience/dependency-ID fields preserve the
client/server content distinction for later cook/streaming owners; they do not
implement dependency closure, imports or streaming. 11b adds a bounded synchronous
[dependency import/cache service](../asset-import-cache.md), enforcing client/server
privacy and shared-only dependencies for shared content. Target keys preserve
separate content roots; source decoders, final cook and streaming keep later owners.
11c adds [bounded private jobs](../asset-import-jobs.md) with owner-fenced
publication, retained outcomes and cancellation through the same CPU services.
No importer enters live simulation/render work. Follow the
[asset checkpoints](asset-plan.md); 11d now qualifies the connected pipeline,
actual async interruption/recovery, privacy and reproducibility under the
[qualification contract](../asset-qualification.md). Full REQ-11 is PASS under
current-machine scope. The [glTF checkpoints](gltf-plan.md) begin with qualified
12a pure bounded source inspection, preserving client/server dependency separation.
12b qualifies [static geometry and hierarchy](../handoffs/12b-gltf-geometry.md),
retaining shared meshes, bounded CPU conversion and instance transforms without
entering live simulation or streaming. 12c qualifies
[images and semantic texture mips](../handoffs/12c-gltf-textures.md) through the
same captured-source owner: 507 fresh outcomes, 48 public-example compiles,
36 actual sanitizer objects and protected packages, including fresh full Server
suites for the private global dependency-lock addition. 12d completes
[materials, typed resource identity and cache/job integration](../handoffs/12d-material-assets.md)
with optional core fallback, bounded engine payloads and unchanged audience/
publication fences. Selected checks follow the testing policy.
[12e integrated qualification](../handoffs/12e-gltf-qualification.md) closes full
REQ-12 with saved GLB/sparse/fallback paths, actual process recovery and an
independent offline oracle. Assignment 13 follows the
[scene rendering checkpoints](scene-rendering-plan.md). Its Camera/MeshRenderer
CPU values are presentation-only and grant no player authority or new replication
fields. Streaming, collision/navigation and animation retain their later owners.

## Historical assessment of the pre-M01 foundation

| Existing work | Assessment and action |
| --- | --- |
| Chunk 00 architecture | Amend now: offline-only release scope, one-scene identity, process-main-thread simulation, fixed client/render scheduling and minimal acceptance games cannot define an MMORPG release. ADRs 0001-0007 now distinguish the planned authority, world, persistence and timing contracts. |
| Engine bootstrap, Editor/Runtime entry points | Keep. Seven owned C++ source/header files contain version/help/argument behavior, not game simulation. No network, ECS, save format, physics or renderer exists to rewrite. |
| CMake target separation | Keep working foundation; extend in M01 before graphics integration. Current Engine is only a tiny common library, and `runtime-only` is a client bootstrap, not a headless server. Add Core/Client/Server boundaries rather than growing GPU dependencies inside a shared server core. |
| Existing boundary checker | Keep its authoring exclusion. M01 adds independent Server/Core roots and rejects client/presentation dependencies even if they were previously classified as runtime-safe. Test transitive, generated and configure-time dependencies; checking for EngineTools alone is insufficient. |
| Dependency pins, formatting, CTest, sanitizers and CI | Keep. Add server-only Linux CI and later fault/network/database/load tiers with real fixtures. No current dependency needs replacing merely because the product is an MMO. No database, transport or hosting vendor is selected yet. |
| Current tests and coverage | Keep the real bootstrap/tooling coverage. It establishes no player capacity, headless server behavior, persistence, simulation or seamlessness. Planned MMO requirements stay NOT_RUN and never enter implemented-surface entries until real code/tests exist. |
| Local agent guidance | Amend now so future work preserves authority, client/server splits, continuous-world coordinates and separate source/database/wire formats. Existing skill names and commands remain valid. |
| `.gitignore` | Existing rules already cover local roadmap, builds, tools, logs and evidence. Keep versioned plans, schemas, fixtures and skills visible. Add future generated database/content staging paths when their actual locations are introduced; do not blanket-ignore assets, SQL or fixture files. |

No C++/CMake/dependency changes are justified in this planning-only update. The
concrete structural changes above are assigned to M01; adding a fake network or
Server target now would not satisfy them. The contract validator is updated to
track the expanded ordered assignment set and reject false future passes.

## Execution order

One assignment at a time; retain working increments and evidence. Original
numbers remain stable for links and historical handoffs. Order is explicit in
manifest schema 3 because lexical/numeric order no longer expresses dependencies.

```text
00 -> 01 -> M01 -> 02 -> 03 -> 04 -> 05 -> 06 -> 07 -> M02
   -> 08 -> M03 -> 09 -> 10 -> 11 -> 12 -> 13 -> 14 -> 15 -> 16 -> 17
   -> 18 -> 19 -> 20 -> 21 -> M04 -> M05 -> M06 -> 22 -> 23 -> 24 -> M07
   -> 25 -> 26 -> 27 -> 28 -> 29 -> 30 -> 31 -> M08 -> 32 -> 33 -> M09
   -> 34 -> M10 -> 35
```

Assignment 01's hosted CPU acceptance and deliberate-failure/red-to-green gate
is complete; the [CI verification handoff](../handoffs/01-ci-verification.md) records
the tested revision and run evidence. **M01's gate is complete.** The
[M01 handoff](../handoffs/M01-headless-server.md) records
implementation/local qualification; the
[hosted follow-up](../handoffs/M01-ci-verification.md) closes its native CPU,
headless Docker and deliberate-failure/restored-success gate. **Assignment 02 is
closed under the explicit current-machine scope amendment; assignment 03 is complete.**
The [Core checkpoint plan](core-plan.md) separates 03a contracts, 03b lifecycle
and 03c scheduling/bounded work. All three pass; the
[03c handoff](../handoffs/03c-time-and-work.md) records the full local Core gate
without adding game services. **04c and full assignment 04 are complete under
the current-machine scope.** The [window/input plan](window-input-plan.md)
records all three completed checkpoints.
The [input guide](../input-contracts.md), [window lifecycle guide](../window-lifecycle.md),
[frame-loop guide](../frame-loop.md) and [04c handoff](../handoffs/04c-frame-loop.md)
describe local input, windows and offline frame scheduling. None grants gameplay
authority. The frame loop reuses Core's existing 60 Hz offline scheduler with
bounded catch-up, first-tick input and explicit pause/step; Server timing retains
its separate policy. Editor/Runtime expose `--graphics` clear presentation and
`--window` diagnostics through that shared offline frame/input pump, with F6/F7
sample controls. Scene rendering, world simulation and game-authoring UI remain
planned. Full `REQ-04` is PASS after final Windows/WSL, native-window and standalone/package
qualification. **05b, swapchain, submission and presentation lifecycle, is
complete under the current-machine scope.**
The
[05 checkpoints](graphics-device-plan.md), [device contract](../graphics-device.md),
[presentation contract](../presentation-lifecycle.md) and
[05b handoff](../handoffs/05b-presentation-lifecycle.md) record the delivered
lifecycle and qualification limits. The completed
[05a handoff](../handoffs/05a-graphics-device.md) retains device validation on both
local GPUs and WSL CPU/Server isolation. The user's 2026-10-18
[nonblocking backlog decision](../backlog.md) authorizes 06b and later development.
**06a, CPU/offline shader tooling, is complete** under the
[06 checkpoint plan](shader-resource-plan.md); its
[handoff](../handoffs/06a-offline-shaders.md) records the scoped verification.
**06b/06c and full REQ-06 are complete.** The [06c handoff](../handoffs/06c-window-distribution.md)
records window/offscreen images, precompiled distribution and local qualification.
Assignment 07 follows [07a/07b/07c](scene-plan.md): entity ownership and world
coordinates, then Transform/hierarchy, then schemas and bounded semantic inspection.
07a is complete with qualification recorded in its [handoff](../handoffs/07a-entity-ownership.md).
07b is complete under the current-machine scope, implementing mandatory
Name/Transform and validated hierarchy on the same single-writer scene. Its
[handoff](../handoffs/07b-transform-hierarchy.md) and
[receipt](../coverage/evidence/07b-transform-hierarchy.json) record 362 passing CPU
CTests and protected dependency/package qualification. The
[transform contract](../transforms.md) keeps cached world matrices in a scene-local
frame, separate from global WorldPosition. It adds no physics body, origin
rebasing, persistence or distributed authority. 07c implements fixed version-1
Name/Transform schemas, pure local validation and bounded revisioned CPU queries;
see the [inspection contract](../scene-inspection.md) and
[07c handoff](../handoffs/07c-schema-inspection.md).
07c and full REQ-07 are PASS under the current-machine scope. The
[07c receipt](../coverage/evidence/07c-schema-inspection.json) records 376 passing
CPU CTests and protected dependency/package checks. M02 is complete under its
[five checkpoints](network-plan.md); M02a is complete with 404 passing CPU CTests
and protected dependency/package checks in the [handoff](../handoffs/M02a-transport-wire.md).
M02b [authentication and owned sessions](../network-sessions.md) is complete; its
[handoff](../handoffs/M02b-owned-sessions.md) records 425 passing CTests and protected
package checks. M02c [replication](../network-replication.md) is complete with
446 passing CTests and protected package checks in its
[handoff](../handoffs/M02c-authoritative-replication.md). M02d interest/budgets is
complete with 460 passing CPU CTests and protected package checks in its
[handoff](../handoffs/M02d-spatial-interest.md). M02e and full REQ-M02 are PASS
under the current-machine scope: the
[handoff](../handoffs/M02e-integrated-qualification.md) and
[receipt](../coverage/evidence/M02e-integrated-qualification.json) record
474 passing CPU CTests, protected packages and 277 unchanged frozen inputs.
Assignment 08, Project and scene persistence, is complete: 08a-08d and full
REQ-08 are PASS under the current-machine scope. The
[08d handoff](../handoffs/08d-integrated-qualification.md) and
[receipt](../coverage/evidence/08d-integrated-qualification.json) record
504 CPU CTests, ten additional standalone Tools checks, all three public
examples and protected packages against 299 unchanged inputs. M03 separately
owns live character and transactional durability; M03 and all six checkpoints are complete;
09a qualifies shared typed single edits and bounded queries on the existing
AuthoredScene owner. Its [handoff](../handoffs/09a-shared-commands.md) and
[receipt](../coverage/evidence/09a-shared-commands.json) record 461 passing CPU
CTests, 12 standalone Tools checks and protected package/API gates. Full REQ-09
remains NOT_RUN. 09b also qualifies [atomic authoring batches and preview](../authoring-transactions.md).
Its [handoff](../handoffs/09b-atomic-batches.md) and
[receipt](../coverage/evidence/09b-atomic-batches.json) record 605 full CPU CTests,
14 standalone Tools checks and protected package/API gates. 09c also qualifies
[shared undo/redo](../authoring-history.md): its
[handoff](../handoffs/09c-shared-history.md) and
[receipt](../coverage/evidence/09c-shared-history.json) record 610 full CPU CTests,
16 standalone Tools checks, 18 public-example compiles and protected gates.
**09d is PASS under the current-machine scope.** Follow the
[retry contract](../authoring-retries.md), [handoff](../handoffs/09d-retained-retries.md)
and [receipt](../coverage/evidence/09d-retained-retries.json): 486 full CPU CTest
executions, 20 additional standalone Tools checks, 21 public-example compiles,
actual sanitizer objects and protected packages pass. Core/Server implementation
is unchanged; their full Server suites remain historical until 09e.
**09e and full REQ-09 are PASS under the current-machine scope.** The
[qualification contract](../authoring-qualification.md),
[handoff](../handoffs/09e-integrated-qualification.md) and
[receipt](../coverage/evidence/09e-integrated-qualification.json) record 625 full
CPU CTest executions across seven profiles, 22 standalone Tools checks, 24 public-
example compiles, actual sanitizer objects and protected packages. Both full
Server suites are refreshed. **Next: 10, FeatureWorld and automated scene runner.** Authored source saves and
local editing do not provide live character or economy durability.
The authoring APIs are not player messages and do not grant gameplay authority.
Presentation stays in Client and cannot acquire authority over server time or world state.
The [final local handoff](../handoffs/02d-final-verification.md)
preserves the Windows lifecycle and isolated Ubuntu CPU/package evidence. The
[graphics checkpoint plan](graphics-plan.md) applies the new local gate to those
observed results. Former baseline GPU rows and independent clean-machine work
are outside active scope, not retrospectively passed. Existing hosted CI remains
useful supplemental evidence; local progress does not require another hosted run.
Earlier handoffs and the assessment above retain their historical repository/gate
status. The probe qualifies its exercised local graphics cases, not a production
renderer, editor or any multiplayer feature. Future gates use the same available
machine and still require actual behavior evidence.

## Inserted assignments and gates

### M01 - Headless server and client/core build separation

After 01, before 02. Introduce EngineCore, EngineClient and a real minimal Server
process as specified by [ADR 0001](../architecture/0001-targets-and-boundaries.md).
Keep existing bootstrap behavior; provide only actual lifecycle/configuration
behavior available at this stage. No networking or simulated MMO success claim.
Record the provisional world/load profile from ADR 0007 without inventing capacity.

Gate: clean Ubuntu 24.04 x86-64 build/start/test with no window, Vulkan, audio,
editor/import or offline shader dependency installed, fetched or linked. Negative
fixtures reject presentation dependencies through transitive links. Validate CLI,
invalid config and bounded shutdown. Add documented server-only preset, CPU CI
job, sanitizer evidence and source/binary/package closure checks. Existing client
presets continue to pass. Do not publish command names before they actually exist.

### M02 - Sessions, transport and bounded replication spine

Execute the [M02a-M02e checkpoint plan](network-plan.md). M02a selects the private
Mbed TLS foundation in [ADR 0011](../architecture/0011-network-foundation.md) and
implements bounded loopback TLS/wire diagnostics plus deterministic fault modeling.
M02b implements [mutual TLS and owned sessions](../network-sessions.md), with
completed local qualification. M02c implements bounded authoritative pose
replication and resynchronization; M02d adds spatial interest and connection budgets.
M02e closes integrated adversity qualification and full REQ-M02 under the
current-machine scope; these foundation results do not establish the complete
LOCAL-MMO-1 gameplay or release workload.

After 03/07 and M01. Select and pin maintained transport/authentication components
using a recorded threat/requirements assessment. Add independent gameplay-wire
versioning, authenticated session ownership, bounded typed intents, reconnect,
baseline/delta state, spatial interest and a deterministic network-fault harness.
Use simple engine-owned entity fixtures before full physics/gameplay integration.

Gate: two real client processes see authoritative entity changes through the
server on this PC using loopback or Windows-to-WSL transport. The selected identity
and transport implementation must run locally without an external account or
service. Incompatible versions, invalid/expired/revoked credentials, forged ownership,
malformed/oversized packets, replay and slow readers reject safely. Loss, jitter,
reorder, duplication, sequence wrap and reconnect preserve bounded memory and
defined state convergence. Private/uninterested fields do not leak. Record actual
bandwidth and replication work; no public editor RPC or shipping test-auth bypass.
Seeded local loss/jitter/partition fixtures are required; real WAN links are not.

### M03 - Durable characters and transactional state

The [six-checkpoint plan](durable-state-plan.md) divides this assignment into
M03a store foundation, M03b owned characters, M03c atomic transactions, M03d runtime
recovery, M03e database migration/restore and M03f integrated qualification.
M03a is PASS under the current-machine scope; its
[handoff](../handoffs/M03a-durable-store.md) records 525 passing CPU CTests and
protected package/API gates. M03b is also PASS under the current-machine scope;
its [handoff](../handoffs/M03b-owned-characters.md) records durable ownership,
revocation and authenticated restart with 539 CPU CTests and protected gates.
M03c atomic transactions are PASS under the same scope; its
[handoff](../handoffs/M03c-atomic-transactions.md) records 553 CPU CTests, bounded
conservation/retry/expiry and protected gates. M03d runtime failure recovery is
PASS: its [handoff](../handoffs/M03d-runtime-recovery.md) records 567 CPU CTests,
bounded worker/session/entity fences, real crash/outage recovery and protected
gates. M03e database migration/restore is PASS: its
[handoff](../handoffs/M03e-migration-restoration.md) records 581 CPU CTests,
validated sequential upgrades/backups, isolated restored restart and protected
gates. M03f and full REQ-M03 are PASS: its [handoff](../handoffs/M03f-integrated-qualification.md)
records 588 CPU CTests, 10 standalone Tools checks and protected gates.
The connected lineage qualifies authenticated runtime operations, crash/outage
reconciliation and isolated restored restart. 09a through 09e are qualified; 10 is next,
separate from this completed durable-state gate.
[ADR 0017](../architecture/0017-atomic-durable-transactions.md) advances the active
schema to 3 and defines the economic operation lifetime.
[ADR 0016](../architecture/0016-owned-durable-characters.md) defines the character
owner and schema-2 compatibility boundary. [ADR 0015](../architecture/0015-durable-store.md)
selects the private local store without adding database authority to clients.

After 08 and M02. Select/pin the transactional persistence integration, distinguish
authored content from live state, define account/character ownership, database
schema migration, operation identity, revision checks and crash recovery. Preserve
durable world/entity IDs across server lifetimes. A module boundary is sufficient;
do not require a service fleet for the first vertical slice.
The store must run in a local process or embedded integration without cloud
credentials. Pin its real dependency when selected; no in-memory substitute for
durable acceptance.

Gate: create/select/save/reconnect a character across actual process restart.
Concurrent stale writes and duplicate requests cannot duplicate inventory or
currency in the transaction fixture. Inject crash/timeout before and after durable
commit; retries resolve one outcome and acknowledged durable effects survive.
Database outage fails critical operations safely. Run real-store migration and
backup/restore fixtures, not only an in-memory mock; record recoverable checkpoint
loss windows and migration rollback constraints. Restore into an isolated local
database/directory; this verifies software recovery, not survival of host or disk
loss.

### M04 - Authoritative character movement and gameplay

Follow the [five implementation checkpoints](authoritative-gameplay-plan.md).
M04a's [handoff](../handoffs/M04a-authoritative-movement.md) records completed
authenticated sequenced movement, native collision and committed corrections.
M04b's [handoff](../handoffs/M04b-client-movement.md) records bounded prediction,
reconciliation and remote interpolation through actual native corrections and
authenticated replica publication. M04c's [handoff](../handoffs/M04c-authoritative-combat.md)
records current-pose targeted combat, bounded server Lua, death and respawn.
M04d's [handoff](../handoffs/M04d-gameplay-lifecycle.md) records connected entity
scripts/contacts, state-preserving reconnect, once-only presentation effects and
original durable-operation replay. M04e's [handoff](../handoffs/M04e-gameplay-acceptance.md)
records connected two-client adversity and headless continuity acceptance. M04 and
full REQ-M04 PASS under that functional profile; M05 is next.

After 18-21 and M02/M03. Add server-owned character movement/collision, input
sequencing, prediction/reconciliation, remote interpolation, bounded history and
authoritative combat/interaction validation. Separate server Lua rules from client
presentation Lua; fixed authoritative updates own outcomes. The final combat
model and any lag compensation require explicit tests and a profile decision.

Gate: movement, collision, cooldowns, range, damage, death/respawn and spawn/despawn
agree across two clients under network adversity. Forged speed, impossible move,
stale target, replayed attack and client item grants reject. Reconciliation does
not repeat durable effects or presentation events. Minimize/pause/disconnect one
client while the world continues. Server runs these cases without graphics/audio.

### M05 - Seamless world streaming, navigation and authority transfer

Follow the [seven checkpoints](seamless-world-plan.md). M05a's
[handoff](../handoffs/M05a-world-cell-foundation.md) records checked local frames
and bounded static development cell content; later checkpoints add
asynchronous residency, collision/navigation, same-process regions, consistent
transfer, separate-process recovery and connected acceptance.
M05b's [handoff](../handoffs/M05b-world-cell-residency.md) records passing CPU
checks for explicit owner publication, retained outcomes, cooperative cancellation
and resident/IO budgets under the [residency contract](../world-cell-residency.md).
M05c's [handoff](../handoffs/M05c-world-traversal.md) records actual static triangle
collision, authored walk-surface navigation, resident pins and owner-bound movement
readiness. M05d's [handoff](../handoffs/M05d-colocated-regions.md) connects
co-located regional grants, overlapping interest, player/NPC travel, projectiles
and original pending durable operations. The [authoring contract](../world-cell-authoring.md)
adds retained human/terminal cell preparation and export. M05e's
[handoff](../handoffs/M05e-fenced-region-handoffs.md) records consistent final
cuts, retained queues/flights/Lua/native owners and schema-4 transactional writer
fencing. M05f's [handoff](../handoffs/M05f-process-region-execution.md) adds actual
Server child execution, portable native/rule state, complete island writer CAS,
bounded routing and child loss/partition recovery. M05g's
[handoff](../handoffs/M05g-connected-world-acceptance.md) connects saved authored
terrain, live residency, native pursuit, staged lossless origin changes, verified
observation faults and measured child/resident budgets. The whole-island profile
keeps one executing child at a time. Full REQ-M05 stays NOT_RUN for deferred native
World cells UI; M06 may proceed under the existing UI backlog amendment.

After 11-13, 18/20 and M04. Implement in reviewable internal steps: (1) global
cell/local coordinates and origin-safe content/collision/navigation streaming,
(2) adjacent regions in one process with overlapping interest and continuous
travel, (3) the same transfer across separate local processes with fencing and
crash recovery.
These are parts of one gate; local streaming alone does not complete M05. Use
validated engine-owned development payloads prepared by EngineTools at this stage;
31/M08 replace and requalify them as final cooked cell/dependency manifests.

Gate: an authored continuous terrain/static-world fixture traverses adjacent cells
and at least two authoritative regions without a loading screen, reconnect, scene
reset or character-ID change. Collision/nav and nearby interactions remain valid
at edges. AI pursuit, targeting, combat/projectiles, interest visibility and a
durable-operation fixture cross the boundary. Actual party/trade continuity is
integrated in M07/M09 after those features exist. Inject destination/source
process loss and shaped local network partition before/after ownership commit;
one owner and one durable outcome remain.
Stale owners cannot write. A consistent tick/input-sequence cut captures final
source state and pending operations; post-cut inputs/completions are routed and
reconciled without losing acknowledged outcomes. Inject mutations and late durable
success between prepare, cut and ownership commit. Asset prefetch/cancel/retry, IO pressure, far-from-origin
precision and bounded resident memory have tests. No generic seamless claim from
two disconnected scenes or rendering-only streaming.

### M06 - Animated characters and dense-world presentation

Follow the [seven implementation checkpoints](character-animation-plan.md).
M06a adds [character assets](../character-assets.md) through the shared import
service. M06b evaluates poses and plays clips from those owned values.
M06c draws skinned characters with the existing viewport renderer.
M06d adds bone attachments, visual equipment changes and tint.
M06e drives [character playback](../character-motion.md) from replicated
motion and the local player's committed corrections.
M06f adds [character LOD](../character-lod.md) and sets the
[crowd measurement profile](character-animation-plan.md#crowd-acceptance-profile).
M06g connects [character authoring](../character-authoring.md) to that
renderer. The [handoff](../handoffs/M06g-character-acceptance.md) records
both local GPU profiles and remaining manual evidence.
[Character animation](../character-animation.md) ·
[GPU character rendering](../character-rendering.md) ·
[Character appearance](../character-appearance.md)

After M05 and 12/13. Extend the static glTF milestone to the explicitly bounded
skeletal profile in [ADR 0006](../architecture/0006-v1-profile.md). Add skinning,
clip sampling/blending, semantic animation state, actor/mesh/animation LOD,
visibility and crowd measurements. Keep authoritative motion independent of
visual root motion and animation events.

Gate: licensed fixtures cover joint limits/weights, bind pose, interpolation,
attachments, loop/transitions and invalid data. Import/cook/reload/renderer behavior
agrees with the profile; LOCAL-MMO-1 uses 32 visible animated actors as the
provisional measurement fixture, not a proven capacity. Record RTX 4070 Laptop
frame/memory/streaming budgets and the Intel correctness/reduced-quality profile
and LOD quality/error thresholds before accepting. Validate origin shifts and
network corrections without broken attachments, unbounded uploads or actor popping
that hides gameplay-relevant entities. Original static assets remain supported.

### M07 - Small MMORPG reference gameplay and UI

Follow the [Wayfarer checkpoints](reference-game-plan.md) after 23/24 and M03-M06.
[World entry](../wayfarer-entry.md) uses the account's roster and the retained regional actor.
[Inventory](../wayfarer-inventory.md) uses the same writer and stores each character's
stacks and retry history in schema 5. [Equipment](../wayfarer-equipment.md)
feeds server combat rules and replicates visible choices to the client.
[Quests](../wayfarer-quests.md) use confirmed NPC interactions and lethal
strikes. A claim commits the item and completion flag together.
[Trades](../wayfarer-trade.md) exchange one stack or part of it per player.
Both players confirm the same revision. A single ticket follows the exchange
across a regional handoff.
[Party membership and chat](../wayfarer-social.md) use authenticated regional
sessions and remain available across co-located handoffs.
[Connected HUD components](../wayfarer-connected-hud.md) observe confirmed
combat, quest progress and recovery separately from predicted input. A local
two-process host draws the HUD over a static prepared scene. Dynamic replicas
and actual UI focus remain open.
Build a small game module and data set covering character selection,
equipment/inventory, a combat/loot/quest loop, death/respawn, atomic two-player
trade, party and bounded authenticated chat. Add HUD/input focus for health,
targeting, actions, confirmed inventory and connection/recovery status. EngineCore
provides contracts; game-specific formulas/content belong to the reference module.

Gate: two distinct authenticated players in real local client processes complete
the loop across an internal region boundary, including
trade in flight and party visibility during handoff, then log out
and reconnect with correct state. Concurrent trade, full inventory, disconnect
during reward/trade, invalid ownership and chat flood fixtures preserve integrity
and enforce limits. Public authoring tools can create the relevant reference
content. A working Tetris demo alone cannot satisfy this assignment.

### M08 - Separate packages, rollout and operational recovery

After 30/31 and M07. Produce distinct client and headless server packages plus
versioned compatible content. Add readiness/health, admission stop/drain, metrics,
redacted logs, administration authorization/audit, database migration, backup/restore,
content authenticity and rollback. Select deployment infrastructure only from
the measured requirements; no hosted deployment is authorized by writing this plan.

Gate: relocate the Windows client package outside the checkout with development
paths removed, and run the Linux server package in an isolated SDK-free Ubuntu
userspace on existing WSL. Both run the reference world on this PC. Client package
contains no server-only rules, credentials or private data; Server excludes all
presentation/authoring dependencies. Failures during drain, content rollout,
migration, restart and restore have observable recovery. Incompatible versions
reject or follow an explicitly tested compatibility window; cached hashes alone
do not establish update authenticity. Exercise process termination and a restored
backup, not just configuration/documentation checks. Local test keys qualify
signature/update-trust behavior without an external signing provider. No additional
machine, public deployment, managed service or off-site backup is required; report
the retained shared-host limitations explicitly.

### M09 - Multi-client seamless MMORPG acceptance

After 32/33 and M08. Retain the original fresh-agent Tetris and physics tests as
tooling regressions. Add a fresh-agent-authored small MMORPG world using documented
public tools and the reference game contracts, with automated real-client/load
drivers and separate multi-process server execution on the same PC.

The available terminal agent uses a fresh context with public discovery/docs/results,
without GUI automation or a required MCP/provider integration. A human then opens,
inspects and continues the same authored world in the editor; both directions of
handoff preserve revisions and content. This complements real-client MMO proof.

Gate: create/save/cook/export/start, authenticate two graphical clients, move/fight/
loot/quest/trade/chat/party, cross regions, reconnect and restore durable state.
Replay with seeded local network adversity and server process failure. Exercise
ADR 0007's provisional LOCAL-MMO-1 profile: 16 active synthetic players and 16
NPCs, all 16 players in a hot spot, at least two separate region processes and
100 crossings. Run the two graphical clients' functional case separately from
the headless load case. Measure rather than claim production capacity. Map each
supported API to tests and a FeatureWorld/MMOWorld or justified external fixture.

### M10 - Local capacity, endurance and development release qualification

After 34 and M09, before 35. Turn the provisional budgets in ADR 0007 into recorded
results on this PC's named CPU/GPU/memory/network/storage, with exact workload,
client counts, NPC density, content and process topology. Compare client and server versions and
separate wall-clock tick lag from tick computation time. Set aggregate memory,
process count, disk/artifact and bounded overload-ramp limits before execution;
do not change workstation/WSL configuration implicitly to achieve them.

Gate: two-hour LOCAL-MMO-1 active workload soak, bounded population/hot-spot ramps,
bandwidth/queue/memory bounds, p95/p99 tick/interaction/correction metrics,
overload/admission behavior,
streaming stalls and recovery/backup drills. No unresolved duplication, acknowledged
durable-state loss, split authority, critical exploit or sustained resource growth.
Publish achieved local workload and CPU/memory/disk/bandwidth costs, remaining limits
and untested conditions. No production concurrency, hosting price, WAN, multi-host
or high-availability claim follows from a same-machine run. If provisional budgets
fail, fix or explicitly amend them with evidence; never lower load, widen tolerances
or relabel idle connections to obtain a PASS.

## Amendments to retained assignments

| Original owner | Added planning constraint |
| --- | --- |
| 02, 05, 06 | Graphics work is client-only behind M01's split; use the two available Windows GPUs under ADR 0010. No native Linux graphics or external hardware requirement. |
| 03, 04 | Separate server monotonic ticks from rendering/input. Client focus/minimize/pause cannot stop a shared world. Define cancellation/backpressure and explicit runtime role. |
| 07, 08 | Region/world identity, authority metadata, checked replica lifetime and global-cell coordinates precede schema commitment. 07b's Name/Transform hierarchy uses a scene-local frame and requires matching authority for parent links. 07c implements fixed schemas and revisioned CPU inspection; source scenes in 08 are authored content, not durable player records. |
| 09, 15-17 | Local authoring services remain distinct from public gameplay and operational admin APIs. Editor previews may visualize server/region data through authorized development adapters. |
| 10 | FeatureWorld remains; later add MMOWorld and isolated multi-process/network/database fixtures. A scene runner alone cannot test distributed ownership. |
| 11-14 | Establish dependency graphs and separate client/server content roots; static meshes are an intermediate profile. Plan async cell streaming without blocking render/simulation or importing sources at runtime. |
| 18-21 | Server-owned movement/physics/spawning and side-qualified Lua; bounded queues, identity and replays. Extend primitive-only collision for world geometry in M05 and animated characters in M06. |
| 22-24 | [Offline play](play-mode-plan.md) owns a disposable runtime Scene. Pause and step apply only to that session. Connected clients continue receiving world state. [Input actions](input-hud-plan.md) are local and must pass through validated intents for live gameplay. [Audio](audio-plan.md) maps replicated events to client sounds once. Server never opens an audio device. Add RPG UI and chat in M07. |
| 25-29 | Preserve visual features; measure dense actors, large-world depth/precision, culling/LOD and streaming cost. Revisit depth/lighting limits only with evidence, not a speculative renderer rewrite. |
| 30, 31 | Coordinate content versions, separate server rules from client payloads, never live-reload critical server state arbitrarily. Requalify M05 streaming against final cooked cell manifests. M08 owns controlled rollout/migration/recovery. |
| 32-35 | Include MMO coverage, local M09 acceptance and M10 workload/recovery gates. Assignment 34 measures the RTX performance profile and Intel correctness/reduced-quality profile. Assignment 35 qualifies a Windows/WSL local development release through relocated packages and an isolated SDK-free server userspace; independent clean machines, remote hosting and production certification are outside scope. Original offline demos alone remain insufficient MMO evidence. |

## Still open, without blocking this planning update

Assignment 08 follows the [persistence checkpoints](persistence-plan.md).
08a's [source formats](../source-documents.md) preserve authored IDs, hierarchy
and an optional stable global-cell origin. They exclude live ownership epochs,
session replicas and account/economy state. 08b's
[capture/activation service](../authored-scenes.md) constructs only authored Scene
scope and validates world/catalog references before replacement. M03 remains responsible for durable
server transactions and recovery; a readable scene codec is not that store.

Combat model, world dimensions/travel speed, content/NPC workload and precise
frame/memory/IO budgets need refinement before their owning implementation gates.
LOCAL-MMO-1 fixes the current small test population; it does not promise final
production concurrency. External hosting, additional platforms and larger-scale
capacity are separate future scope decisions rather than blockers in this plan.
Transport/auth/database/terrain/navigation dependencies require measurements and
pinning at first integration. Neither the current bootstrap nor the new documents
prove any MMO feature, scale or release support.
