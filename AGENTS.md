# Shark repository instructions

## Scope and source control

Only update [README.md](README.md) when the user explicitly requests it.
Keep it a short, plain summary of implemented features. Record routine progress,
verification details and scope limitations in the relevant docs and handoffs.

Read the assigned roadmap increment, [architecture decisions](docs/architecture/README.md),
the affected domain contracts below and latest relevant [handoff](docs/handoffs/)
before changing code. Extend existing systems and work on the requested increment.
Inspect `git status --short`, `git branch --show-current` and `git log -1 --oneline`;
if no commit exists, report that fact. Preserve unrelated work.

The ignored `AI_Game_Engine_Agent_Roadmap.txt` is optional local context. If absent,
use the versioned [requirements](docs/coverage/requirements.json), execution plan
and handoff; report genuinely missing instructions rather than inventing them.
Builds and CI must not depend on the local roadmap.

**The user owns staging, commits and pushing.** Never run `git add`, stage through
another tool, commit or push, including from tests or temporary repositories.
Leave reviewable changes and provide suggested commit text after updates.
Review [.gitignore](.gitignore) each increment: ignore generated outputs, caches,
local environments and the local roadmap, while keeping source, fixtures, skills
and documentation eligible for version control.

## Product and current scope

Shark targets a **seamless open-world MMORPG**, with human editor users and
terminal-based LLM agents as equal development audiences. Read the
[MMORPG plan](docs/roadmap/mmorpg-plan.md), [ADR 0007](docs/architecture/0007-mmorpg-architecture.md)
and [human/agent plan](docs/roadmap/human-agent-plan.md) before system or API design.
Original assignments 00-35 keep their IDs; M01-M10 follow the manifest's explicit
`assignment_order`. Do not infer execution order from numeric IDs alone.

The [current-machine scope](docs/architecture/0010-current-machine-scope.md)
limits required qualification to this Windows PC's RTX 4070 Laptop and Intel GPUs,
plus CPU/headless Server work in retained WSL2 Ubuntu. Use local processes,
loopback or Windows/WSL connections, deterministic network faults, local storage/
backups and available desktop/audio devices. Use ADR 0007's explicit LOCAL-MMO-1
workload. Do not change host/WSL resource or kernel settings, require additional
hardware/cloud/accounts, or claim production capacity from local tests. Native
Linux graphics is outside scope. Mac support, CI, packages and hardware requirements
are retired by [ADR 0009](docs/architecture/0009-windows-linux-platform-scope.md).
Hosted CI is supplemental; remote branch protection is unchanged.

**Manual UI testing is paused by explicit user instruction on 2026-11-01.**
Do not interact manually with actual Editor/desktop UI, including through computer
use, until the user explicitly resumes it. Continue coding and appropriate
headless or automated checks under the [testing policy](docs/testing-policy.md).
Automated windowed GPU fixtures that require no manual UI remain eligible under
the policy and run serially. The user explicitly deferred 20d's outstanding
native interactive checks to [BL-20D-UI-01](docs/backlog.md#deferred-items) and
authorized 20e; unperformed checks remain NOT_RUN and full REQ-20 stays NOT_RUN.
Preserve prior evidence and failures.

**Current handoff: [M07h, connected replicas](docs/handoffs/M07h-connected-replicas.md).**
Follow [ADR 0098](docs/architecture/0098-wayfarer-connected-replicas.md) and the
[replica contract](docs/wayfarer-connected-replicas.md). Only the verified,
session-authorized replica stream supplies display proxies. Preserve ACK/resync
sequencing, baseline loss, viewport bounds and full replica transforms. The
package and development world have no verified shared coordinate-frame identity;
box proxies assume numeric alignment and do not provide player picking or rigs.
The [M07h HUD handoff](docs/handoffs/M07h-wayfarer-hud.md),
[ADR 0097](docs/architecture/0097-wayfarer-connected-hud.md) and
[HUD contract](docs/wayfarer-connected-hud.md) remain applicable. Preserve
their session, life, revision, verified-frame and prediction boundaries.
Actual UI focus behavior remains open.
Full REQ-M07 remains NOT_RUN. Manual UI and audible checks remain paused.

The [M07g handoff](docs/handoffs/M07g-wayfarer-social.md) remains applicable.
Follow [ADR 0096](docs/architecture/0096-wayfarer-social.md) and the
[social contract](docs/wayfarer-social.md). Preserve authenticated party
membership across reconnect and co-located handoff, and bind invitations to
the invitee's session and life. Chat checks both participants and party
revision at delivery. Preserve bounded queues and account rate limits.
Full REQ-M07 remains NOT_RUN. Manual UI and audible checks remain paused.

The [M07f handoff](docs/handoffs/M07f-wayfarer-trade.md) remains applicable.
Follow [ADR 0095](docs/architecture/0095-wayfarer-trade.md) and the
[trade contract](docs/wayfarer-trade.md). Bind both approvals to one offer
revision and both actual sessions and lives. Reserve both accounts on one
ticket. Preserve both writers, exact requests and paired receipts through
handoff or reconnect. Never retry an uncertain exchange with new bag
sequences. Collect results on the host and authorize each private read.
Full REQ-M07 remains NOT_RUN. Manual UI and audible checks remain paused.

The [M07e handoff](docs/handoffs/M07e-wayfarer-quests.md) remains applicable.
Follow [ADR 0094](docs/architecture/0094-wayfarer-quests.md) and the
[quest contract](docs/wayfarer-quests.md). Capture only the regional owner's
committed giver interactions and lethal strikes. Keep the original accepted
rule and enemy life while earlier bag operations settle. Preserve prepared
requests, claimed flags and inventory v1/v2/v3 reads alongside v4.

The [M07d handoff](docs/handoffs/M07d-wayfarer-equipment.md) remains applicable.
Follow [ADR 0093](docs/architecture/0093-wayfarer-equipment.md) and the
[equipment contract](docs/wayfarer-equipment.md). Keep equipped singletons
in the bag. Preserve resolved power on retries and apply fresh commits only
on drain. Use the current writer for combat and replicate only visual choices
to eligible player lives.

The [M07c handoff](docs/handoffs/M07c-wayfarer-inventory.md) remains applicable.
Follow [ADR 0092](docs/architecture/0092-wayfarer-inventory.md) and the
[inventory contract](docs/wayfarer-inventory.md). Use the actual session and
persisted writer. Preserve character-scoped stack IDs, revision and sequence,
the original prepared request and its historical result through reconnect
and handoff. Grants require trusted catalog resolution. Upgrade to schema 5
only through offline migration with a verified backup.

The [M07b handoff](docs/handoffs/M07b-wayfarer-entry.md) remains applicable.
Follow [ADR 0091](docs/architecture/0091-wayfarer-entry.md) and the
[entry contract](docs/wayfarer-entry.md). Recheck the authenticated roster and
settled regional writer before login. Only explicit reconnect can restore a
detached actor. Preserve life and original pending operations across fresh
session and stream identities.

The [M07a handoff](docs/handoffs/M07a-wayfarer-catalog.md) remains applicable.
Follow the [reference game plan](docs/roadmap/reference-game-plan.md),
[ADR 0090](docs/architecture/0090-wayfarer-catalog.md) and
[catalog contract](docs/wayfarer-catalog.md). Keep game rules in SharkWayfarer
and source I/O in Tools. Preserve project and scene identity, exact file revisions
and atomic item/quest validation. Authoring never grants player or server authority.

The [24g handoff](docs/handoffs/24g-audio-acceptance.md) remains applicable.
Follow [audio acceptance](docs/audio-acceptance.md). Keep the four-entity
baseline stable. Copy the companion beacon project into scratch before import.
Compare real mixed blocks and keep the terminal example silent. The 24f
listening failure remains open. Full REQ-24 stays NOT_RUN for paused audible
and native UI checks.

The [24f handoff](docs/handoffs/24f-audio-output.md) remains applicable.
Follow [Windows output](docs/audio-output.md) and [ADR 0089](docs/architecture/0089-audio-output.md).
Only the host services the default endpoint. Publish one copy of each
completed mixer block. Join the callback before clearing the queue. Drop
stale playback on device loss without changing the simulation. Preserve one
miniaudio profile per binary. Keep terminal play and normal tests device-free.
Separate simulated faults, endpoint delivery and listener evidence.
**Audible tests are paused by the user as of 2026-12-25.** Do not play
diagnostic sounds or launch audible fixtures until explicitly resumed.
Preserve [BL-24F-AUDIO-01 and BL-24G-AUDIO-01](docs/backlog.md#deferred-items).
Keep automated checks silent. Manual UI remains paused.

The [24e handoff](docs/handoffs/24e-combat-audio.md) remains applicable.
Follow [combat audio](docs/combat-audio.md) and [ADR 0088](docs/architecture/0088-combat-audio.md).
Use one CombatClient for sound and motion. Only new committed effects may
trigger local one-shots. Preserve combat results when playback drops.
Keep the binding across regional handoffs and replace it on reconnect or
a new life.

The [24d handoff](docs/handoffs/24d-offline-audio-play.md) remains applicable.
Follow [audio play](docs/audio-play.md) and [ADR 0087](docs/architecture/0087-offline-audio-play.md).
EngineAudio owns the device-free mixer for Tools and Runtime. Keep miniaudio
out of Core and Server. Client Lua targets self only. Publish once after
successful dispatch, with 800 stereo frames per completed audio tick. Preserve
original receipts, faulted ticks and last complete observations. Startup v3
binds all referenced PCM and attribution with optional scripts. Loose audio
launch rejects. Manual UI remains paused under BL-24C-UI-01 and BL-24D-UI-01.

The [24c handoff](docs/handoffs/24c-scene-audio.md) remains applicable.
Follow [scene audio](docs/scene-audio.md) and [ADR 0086](docs/architecture/0086-scene-audio.md).
Keep settings inert and preserve v1 through v4 bytes without audio. Resolve
clips on the client and publish each revision's gain and voice changes together.
Use one enabled listener, the shared render origin and checked entity generations.
Native Inspector interaction is deferred under BL-24C-UI-01.

The [24b handoff](docs/handoffs/24b-offline-audio-mixer.md) remains applicable.
Follow the [mixer contract](docs/audio-mixer.md) and [ADR 0085](docs/architecture/0085-offline-audio-mixer.md).
Preserve independent cursors, owner-side reclamation, checked handles and
one bounded FIFO snapshot per render. Keep the callback free of allocation,
blocking locks, file access and scene mutation. Manual UI testing remains paused.

The [24a handoff](docs/handoffs/24a-audio-clips.md) remains applicable.
Follow the [audio plan](docs/roadmap/audio-plan.md), [clip contract](docs/audio-clips.md)
and [ADR 0084](docs/architecture/0084-audio-clips.md). Keep source decoders
private to Tools. Client consumes checked PCM. Server resolves no audio
dependencies. Preserve source-frame loop points and the last valid cache
entry.

The [23f handoff](docs/handoffs/23f-input-hud-acceptance.md) remains applicable.
Automated acceptance passed across Editor play, Runtime and the terminal
protocol. Keep named input and HUD state local to each play session.
The native scene smoke takes an independent expected display DPI. At 150%
use `--dpi 144`. Manual interaction stays deferred under BL-23B-UI-01,
BL-23D-UI-01 and BL-23E-UI-01. Full REQ-23 stays NOT_RUN.

The [23e handoff](docs/handoffs/23e-play-hud.md) remains applicable.
Follow [ADR 0083](docs/architecture/0083-play-hud.md) and the
[HUD contract](docs/play-hud.md). Keep the last complete client display
through faults, combine manual pause at the host and preserve original
terminal receipts. Use the same final depth-preserving overlay in both
viewports. Keep Shark Five source, pinned provenance and notices together.

The [23d handoff](docs/handoffs/23d-packaged-runtime-play.md) remains applicable.
Follow [ADR 0082](docs/architecture/0082-packaged-runtime-play.md) and the
[Runtime contract](docs/runtime-scenes.md#packaged-play). Use the shared
Core offline simulation for preview and packaged client scripts. Keep
inspection inert, loose scripted scenes rejected and v1 packages static.
Preserve tick admission, last-valid reload and reverse teardown.
Manual controls remain deferred under BL-23B-UI-01 and
BL-23D-UI-01. Full REQ-23 stays NOT_RUN.

The [23c handoff](docs/handoffs/23c-client-script-packages.md) remains applicable.
Follow [ADR 0081](docs/architecture/0081-client-script-packages.md) and the
[export contract](docs/standalone-export.md#client-scripts). Keep the saved
and retained staging paths shared. Require explicit client metadata and exact
source and sidecar revisions. Validate the bundle against enabled references
and retain owned snapshots without opening project files in Runtime.

The [23b handoff](docs/handoffs/23b-play-input.md) remains applicable.
Follow [ADR 0080](docs/architecture/0080-play-input.md). Stage named input with
the original play operation. Consume edges once at the next fixed tick and
cancel capture on focus loss. Only client fixed callbacks with a supplied frame
can inspect actions. Native checks stay deferred under BL-23B-UI-01.

The [23a handoff](docs/handoffs/23a-input-actions.md) remains applicable.
Follow the [23 checkpoints](docs/roadmap/input-hud-plan.md),
[ADR 0079](docs/architecture/0079-input-actions.md) and
[action contract](docs/input-actions.md). Core owns named tick frames.
Client owns physical bindings. Resolve each consumed tick once, keep
replays independent of later remapping and preserve pause and focus
cancellation.
Keep the retained play clock and exact operation receipts. Local actions
cannot grant server authority. Full REQ-23 stays NOT_RUN.

The [22d handoff](docs/handoffs/22d-play-acceptance.md) remains applicable.
Follow the [acceptance procedure](docs/play-acceptance.md). Keep offline
controls local to the play session. Connected ticks, prediction, replication
and explicit recovery proceed independently. Full REQ-22 stays NOT_RUN for
[BL-22C-UI-01](docs/backlog.md#deferred-items). Manual UI testing stays paused.

The [22c handoff](docs/handoffs/22c-play-controls.md) remains applicable.
Follow the [completion contract](docs/physics-preview.md#completion-and-recovery).
Current status and original receipts have distinct lifetimes. Preserve the
owner's admission signal, exact pending input and scoped Stop recovery.

The [22b handoff](docs/handoffs/22b-play-timing.md) remains applicable.
Follow [ADR 0078](docs/architecture/0078-offline-play-timing.md). The retained
PlaySession owns the only offline scheduler. Keep clock samples and blocked
polls in exact operation retries. Hold the committed pose across resume until
the first fresh tick. Legacy starts without a sample remain paused for batches.

The [22a handoff](docs/handoffs/22a-play-lifecycle.md) remains applicable.
Follow the [play mode plan](docs/roadmap/play-mode-plan.md),
[preview contract](docs/physics-preview.md) and [ADR 0077](docs/architecture/0077-offline-play-lifecycle.md).
Use one retained PlaySession. Save takes the authored revision. Discard scripts,
physics and runtime Scene in order. Keep original start, operation and Stop
receipts and the project write guards.

The [M06g handoff](docs/handoffs/M06g-character-acceptance.md) remains applicable.
Use the [shared profile](docs/character-authoring.md) and [ADR 0076](docs/architecture/0076-character-authoring-and-crowds.md).
Keep character settings on the existing sidecar. Resolve clips, sockets and LOD
from a fresh client import. Preview and capture never change gameplay or Scene
state. Reuse offscreen storage only after successful completion and readback.
Preserve the original crowd budgets and report the two device profiles separately.
Manual interaction stays deferred under BL-M06G-UI-01. Full REQ-M06 stays NOT_RUN.

The [M06f handoff](docs/handoffs/M06f-character-lod.md) remains applicable.
Follow the [LOD contract](docs/character-lod.md) and
[ADR 0075](docs/architecture/0075-character-lod.md). Use fresh view instance
IDs on life changes, current placement and a single displayed pose for body
and gear. Keep focused actors at full detail. Never omit visible gameplay
actors under pressure. Preserve source residency, projected error checks,
shared upload accounting and atomic view history. Preserve the [crowd profile](docs/roadmap/character-animation-plan.md#crowd-acceptance-profile).
Full REQ-M06 remains NOT_RUN. The manual UI pause applies.

The [M06e handoff](docs/handoffs/M06e-character-motion.md) remains applicable.
Follow the [motion contract](docs/character-motion.md) and
[ADR 0074](docs/architecture/0074-character-motion.md). Publish checked
horizontal motion and the completed tick with authorized replica poses.
Keep player life private and replace the replica on respawn. Preserve v1
pose-only and control traffic, pending ACKs and atomic pose/motion history.
Use one timed remote sample and committed local corrections for playback.
Root motion and attachments remain visual.

The [M06d handoff](docs/handoffs/M06d-character-appearance.md) remains applicable.
Bind sockets and equipment to the exact immutable rig used by the animator.
Resolve rigid prepared mesh leases in a complete revision-checked update.
Preserve full animated joint, socket and item transforms and per-item tint.
Keep appearance state visual.
Full REQ-M06 remains NOT_RUN. See the [appearance contract](docs/character-appearance.md)
and [ADR 0073](docs/architecture/0073-character-appearance.md).

The [M06c handoff](docs/handoffs/M06c-character-rendering.md) remains applicable.
Follow the [GPU character contract](docs/character-rendering.md) and
[ADR 0072](docs/architecture/0072-character-rendering.md). Bind each borrowed
animator to its own prepared rig and publish an owned viewport request. Preserve
asset-space joint palettes, origin-relative actor placement, rigid full node
transforms and the static path. Keep upload budgets and all skinned frame
resources under the existing completion owner. GUI viewport equality includes
influences, palettes and the skinned artifact. The manual UI pause applies.

The [M06b handoff](docs/handoffs/M06b-character-animation.md) remains applicable.
Follow the [animation contract](docs/character-animation.md) and
[ADR 0071](docs/architecture/0071-character-animation.md).
Share the immutable character definition and keep each animator's pose and clocks
local to that animator. Compose full local TRS parent first. Preserve ordered
`joint_to_asset * inverse_bind` palettes, clamp/loop endpoints, shortest-arc
rotation and atomic transition rejection. Apply actor
placement once to the skinned asset-space geometry. Gameplay retains movement
and effects authority. Full REQ-M06 remains NOT_RUN and manual UI stays paused.

The [M06a handoff](docs/handoffs/M06a-character-assets.md) remains applicable.
Follow the [M06 checkpoints](docs/roadmap/character-animation-plan.md),
[ADR 0070](docs/architecture/0070-character-assets.md) and
[character contract](docs/character-assets.md). Keep static glTF separate from
the explicit client character importer. Preserve dense parent-first nodes,
palette order, inverse binds, split-vertex influences, exact local TRS, original
clip keys and checked Core reload. The Tools cache retains the richer appearance.

The [M05g handoff](docs/handoffs/M05g-connected-world-acceptance.md) remains applicable.
Follow [ADR 0069](docs/architecture/0069-connected-world-streaming.md), the
[acceptance procedure](docs/seamless-world-acceptance.md) and
[process contract](docs/region-process-execution.md). Real Server children stream
from an immutable bounded catalog while ticks continue; drain publishes content.
Normal checkpoints retain committed residency, but transfer requires original jobs
settled and taken. Gateway job tickets fence the child incarnation. Only validated
collision proxies may change the otherwise fixed gameplay topology; preserve
occupied/contact/spawn detach guards and last-valid content.
Native pursuit checks actual target session/life and support. Retain only already
adopted world steering anchors under current native/graph agreement, rebuild fresh
paths and preserve existing tolerances and native progress checks.
Image v2 retains v1 compatibility. Staged cell-aligned origin changes must preserve
complete global and packed native values exactly, including pending body targets.
The gateway retains its original client frame and existing wire/session/replica
identities. Post-effect capture/publication failures require recovery. Full REQ-M05 stays
NOT_RUN for native World cells interaction under BL-M05D-UI-01; manual UI remains
paused and independent backlog statuses are unchanged.

The [M05f handoff](docs/handoffs/M05f-process-region-execution.md) and
[ADR 0068](docs/architecture/0068-process-region-execution.md) remain applicable.
RegionGateway retains actual player/session, original durable-operation and
recipient owners; live TLS transports are borrowed per call. Transfer the complete
interacting native island and every player writer atomically, including stationary
players. Source handles are relocation keys, not imported authority. Preserve
forces/targets, contact pairs/watermarks, FIFO/life/history and original flights.
Jolt solver caches are rebuilt. Portable rules use fresh VMs with eight explicit
int64 slots from first evaluation; ordinary mutable VMs and entity scripts reject.
Persist actual image bytes before SQL and bind their SHA256 to every cut request.
Checkpoint complete input/tick state before publishing. Buffered post-cut intents
remain unadmitted; uncertain routes retain original immutable receipts without
spending session sequence again. Timeout grants no authority; recovery confirms
old child exit and settles original SQL before fresh instance/all-writer CAS.
Normal close observes clean worker exit. Child recovery does not restore gateway
sessions or automatically resolve storage uncertainty. This remains one executing
whole island, not simultaneously independent neighboring simulations.

The [M05e handoff](docs/handoffs/M05e-fenced-region-handoffs.md) remains applicable. Follow the
[M05 checkpoints](docs/roadmap/seamless-world-plan.md),
[ADR 0067](docs/architecture/0067-fenced-region-handoffs.md),
[cut contract](docs/gameplay-transfer-cuts.md) and
[durable ownership](docs/regional-ownership.md). Persistent RegionWorld mode
requires actual durable claims. Prepare can overlap gameplay; cut freezes the
whole shared native/gameplay island at the latest complete tick. Preserve full
FIFO/accepted/applied/shared-session watermarks, life/history/deadlines, original
incoming/outgoing flights and pending saves/economic requests. Exact native,
Lua, interest, session and worker owners remain retained; cut bytes/digest cannot
install portable native or VM state. Execution permits fence stale lower owners.
Store schema 4 validates captured writers inside checkpoint/economic transactions
and commits ownership CAS with the exact last-cut receipt. Historical 1/2/3
migration preserves economics and invents no ownership. Source/prepared/player
wire formats are unchanged. Unknown commits stay frozen; only exact persisted
receipt reconciliation can activate the successor. Preserve readiness fences,
500ms clock-budget reporting and bounded terminal receipt release. Never
timeout-abort unknown ownership or rewrite original worker requests.
M05f extends these retained local owners through the explicit portable profile above.

The [M05d handoff](docs/handoffs/M05d-colocated-regions.md),
[regional contract](docs/region-world.md) and
[ADR 0066](docs/architecture/0066-colocated-regions.md) remain applicable. RegionWorld privately owns
movement/combat/interest over one shared Scene/native/traversal island. Current
grants gate ingress before session sequencing and rotate after committed movement;
crossing preserves actors, streams, replicas, cooldowns and original durable
requests/tickets. NPCs use checked native bodies and the same fixed tick. Preserve
full-segment coverage, availability versus privacy and partial-effect faults.
The default M05d functional mode remains explicit; its co-located grants are not
distributed leases or persisted writer tokens. Use persistent mode for later
transfer work; keep regional writers, grants, execution and session epochs distinct.
Follow the [projectile contract](docs/authoritative-projectiles.md): kind 3 uses
bounded current-native straight flight and one original final outcome; legacy v1
bytes remain stable alongside v2. Preserve full original flight state for later
cuts. [Cell authoring](docs/world-cell-authoring.md) shares retained human/terminal
commands, exact revisions, fresh target asset closure and digest-bound create-only
publication. Inspection observes current bytes, not lost durability receipts.
Native World cells interaction is deferred under BL-M05D-UI-01.

The [M05c traversal contract](docs/world-traversal.md) and
[ADR 0065](docs/architecture/0065-world-traversal.md) remain applicable.
Keep cells separate from region authority. Portal offers use the graph's exact
frame arithmetic and skip only exactly reached endpoints before one nonzero
segment; never widen tolerances or teleport pursuit progress.
Cell v2 adds explicit terrain/walk geometry; v1 remains compatible. Native mesh
proxies have no authored RigidBody; check optional PhysicsBodyState settings.
Traversal pins exact resident generations until native detach, prepares whole
navigation candidates before publication and fences old paths. Preserve the
single-layer authored centerline profile, explicit fixed frames and checked native
movement before adopting pursuit progress. Movement/combat must supply their
declared traversal instance, origin and exact Scene/PhysicsWorld context; missing
readiness consumes an input as a horizontal stop. Close traversal before its
borrowed owners; native faults require explicit close/reconciliation, not replay.
M05a/b [content](docs/world-cells.md) and [residency](docs/world-cell-residency.md)
contracts remain applicable: one byte reader, explicit owner drain, retained
terminal receipts, last-valid replacement and pending/peak reservations.
Full REQ-M05 remains NOT_RUN pending later connected streaming/transfer gates.

The [M04e handoff](docs/handoffs/M04e-gameplay-acceptance.md) remains applicable.
M04 and full REQ-M04 PASS under the declared current-machine functional profile.
Follow [gameplay acceptance](docs/gameplay-acceptance.md); preserve the distinction
between shaped verified observations, reliable player/replica traffic and native
physics. M05 owns seamless streaming and authority transfer under the
[MMORPG plan](docs/roadmap/mmorpg-plan.md). The manual UI pause
and independent backlog statuses remain unchanged.

The [M04d handoff](docs/handoffs/M04d-gameplay-lifecycle.md) remains applicable.
Follow the [lifecycle contract](docs/gameplay-lifecycle.md) and
[ADR 0062](docs/architecture/0062-gameplay-lifecycles.md). The same retained owners
now order session detach, entity fixed callbacks, native movement, owned contacts
and combat/life transitions. Preserve contact watermarks, subtree/transitive-spawn
teardown, original mutation receipts and partial-effect reports. The first admitted
step fixes its optional script owner; omission/replacement cannot bypass lifecycle.
Reconnect needs a fresh actual ready session/transport for the exact retained
entity; preserve health,
cooldown, death deadline and last living pose while rotating ephemeral bindings.
Attached and detached records share the 32-actor limit. Combat-managed body changes
must not silently rebind stale generations. CombatClient emits owned presentation
outcomes once, freezes effects on gaps and requires explicit same-binding resync;
new lives construct new owners. Publish one canonical recipient state per tick.
Durable uncertainty retains the original request/OperationId across reconnect.

The [M04c handoff](docs/handoffs/M04c-authoritative-combat.md) remains applicable.
Follow the [combat contract](docs/authoritative-combat.md) and
[ADR 0061](docs/architecture/0061-authoritative-combat.md).
The initial targeted-melee profile resolves after committed movement with current
range/LOS, tick cooldowns, bounded value-only server Lua and no historical rewind.
Preserve actual session/shared-sequence admission, fresh checked life/body/stream
identities, movement release on death, explicit respawn and partial-effect reports.
Combat outcomes are ephemeral and grant no durable reward. Replayed action IDs
reject; retained outcomes are not original-request retry receipts. Owned contact
delivery through the optional server ScriptRuntime follows M04d's host ordering.

The [M04b handoff](docs/handoffs/M04b-client-movement.md) remains applicable.
Follow the [client movement contract](docs/client-movement.md) and
[ADR 0060](docs/architecture/0060-client-movement-presentation.md).
Prediction owns at most eight unacknowledged inputs and uses immutable prepared
bytes with atomic FIFO/history publication. Preserve separate session/input/tick
identities, exact retained receipts, server correction fences and explicit
suspension on rejection or uncertainty. Approximate replay cannot veto a valid
server correction or emit gameplay/durable/presentation effects. Timed ReplicaClient
history publishes atomically with its existing cache; duplicates never retime,
samples keep current live topology and affine fallback preserves a full committed
pose. CharacterAuthority's narrow publication/control adapters retain its private
session owner and durable-world boundary. Preserve the explicit movement model.

The [M04a handoff](docs/handoffs/M04a-authoritative-movement.md) remains applicable.
Follow the [M04 checkpoints](docs/roadmap/authoritative-gameplay-plan.md),
[movement contract](docs/authoritative-movement.md) and
[ADR 0059](docs/architecture/0059-authoritative-character-movement.md).
The server-only movement adapter uses actual CharacterAuthority admission and the
existing leased PhysicsWorld: 20 Hz, three collision substeps, bounded directions,
one input per tick and committed corrections. Preserve shared session command
sequencing, separate fresh movement streams/input IDs, exact live transport and
entity/body fences, explicit local origins and terminal fault semantics. Queued
input never grants later authority. Its primitive movement profile remains explicit.

The [21e handoff](docs/handoffs/21e-prefab-acceptance.md) remains applicable.
Follow the [prefab checkpoints](docs/roadmap/prefab-plan.md),
[source contract](docs/prefab-assets.md) and [ADR 0057](docs/architecture/0057-prefab-source-assets.md).
The CPU Tools codec shares bounded SourceEntity validation and preserves one rooted
prefab-local hierarchy. Nesting rejects. [Instance commands](docs/prefab-instances.md)
retain explicit fresh entity IDs, local reference remapping, Name/Transform overrides
and source extras through shared atomic authoring/history/retries. Keep the exact
prepared command for uncertain retries; preparing again is a new intent.
[Runtime spawning](docs/runtime-spawning.md) uses Core value templates, an explicit
revocable trusted-host grant and one ordered deferred queue with contact writes.
Preserve dual script/physics leases, complete transform/body/script initialization,
reverse teardown and original partial-effect receipts. Runtime actors are ephemeral;
no durable entity/reward operation is exposed. [Editor/terminal prefab workflows](docs/prefab-authoring.md)
now share exact source tokens, separate metadata/source publication and immutable
prepared commands through the retained project owner. Instantiation uses existing
mutation outcomes and one history group; preserve the original ID map for retries.
Source write uncertainty and instance mutation uncertainty remain separate.
Play and close/discard gates include prefab drafts. Actual native interaction is
deferred under BL-21D-UI-01; full REQ-21 stays NOT_RUN. 21e connects validated
source-to-Core preparation, 32 saved authored instances, repeated contact spawning,
owner reloads and automatic offscreen GPU lifetime checks on both GPUs. Follow
[prefab acceptance](docs/prefab-acceptance.md). Ordinary Name writes still reject
under the physics lease; do not widen authority to satisfy a fixture. Runtime
values own content references, not source metadata or cooked closure. The next
assignment in manifest order is M04, authoritative movement and gameplay, under
the existing UI backlog amendment. Preserve root-only
bodies and source, runtime, authority and durable identity boundaries.

The [20e physics handoff](docs/handoffs/20e-physics-acceptance.md) remains applicable.
The connected CPU checks pass, including private native-contact scope instrumentation,
no Lua entry during contact collection, paused scheduling, ordered owner dispatch,
deferred recreation, stale exits and reverse teardown. The locked Jolt job profile is
single-threaded; do not infer multiworker or live-server qualification. Full REQ-20
remains NOT_RUN for the explicitly deferred native 20d UI checks. Assignment 21
follows in manifest order: prefabs, spawning and safe entity mutation. Preserve the
shared Scene/physics owners, checked generations and bounded contact mutation queue.

The [20d handoff](docs/handoffs/20d-physics-inspection.md) records physics inspection.
Implementation and focused CPU checks are complete. Native interactive overlay
evidence is deferred as above; do not claim GPU overlay qualification. Follow
the [inspection contract](docs/physics-debug-inspection.md) and
[ADR 0056](docs/architecture/0056-physics-debug-inspection.md). Body and spatial
observations share the retained preview owner and fence session/tick/operation
sequence; preserve complete-or-error queries, checked filters and source isolation.
The opt-in screen-space Editor overlay approximates committed collider/query
geometry, uses the displayed camera and image clipping, cannot authorize picking
and warns if its 2,048-line display budget truncates. The connected CPU acceptance
for 20e is recorded in its handoff; native UI remains deferred.

The [20c handoff](docs/handoffs/20c-lua-physics-contacts.md) records Lua physics contacts.
Follow the [Lua physics contract](docs/physics-lua.md) and [ADR 0055](docs/architecture/0055-lua-physics-contacts.md). Trusted hosts supply the existing physics owner to ScriptRuntime calls; Region scope alone is not authority. Preserve bounded owned queries, server-only fixed/contact writes, and client read-only preview. Native callbacks never execute Lua. The creating thread drains contact observations and queues at most 64 callback writes until the batch ends, then rechecks participants and applies changes in order. Preserve captured settings for checked self-body removal/recreation, fresh generations, original event receipts and contextual partial-effect failures; drain removal exits before another step. Preview retries never redeliver callbacks. Full REQ-20 remains NOT_RUN.

The [20b handoff](docs/handoffs/20b-physics-queries.md) records bounded physics queries.
Follow the [query contract](docs/physics-queries.md) and [ADR 0054](docs/architecture/0054-physics-queries.md).
PhysicsWorld provides bounded complete filtered ray, sphere-overlap and axis-aligned
box-overlap observations under its creating-thread Scene lease. Preserve bilateral
layer/mask and trigger/checked-ignore filtering, finite packed-coordinate bounds,
explicit overflow rejection, deterministic sorting, provenance and checked owned
body/entity generations. Fraction-zero ray hits have no normal. Results are
historical observations and never authorize later mutation or cross-region/player
access.

The [20a handoff](docs/handoffs/20a-physics-body-controls.md) records body controls.
Follow the [interaction checkpoints](docs/roadmap/physics-interaction-plan.md),
[body-control contract](docs/physics-controls.md) and [ADR 0053](docs/architecture/0053-physics-body-controls.md).
The existing owner-thread PhysicsWorld exposes checked dynamic velocity, impulse
and accumulated next-tick force under the live Scene lease. Validate finite bounded
native values and body/Scene generations. Rejected pre-native steps preserve pending
force; successful step, teleport, end and teardown clear it. Immediate impulses and
velocity writes retain queued force; native integration still has existing speed
ceilings. Physics Scene axes are distinct from global cell identity. No player,
client presentation or replica gains authoritative gameplay control. Full REQ-20
remains NOT_RUN.

The [19d handoff](docs/handoffs/19d-script-preview.md) records connected Lua preview.
REQ-19 passes under current-machine scope; follow the [Lua checkpoints](docs/roadmap/lua-plan.md),
[Script contract](docs/script-components.md), [runtime contract](docs/script-runtime.md),
[preview contract](docs/physics-preview.md) and [ADR 0052](docs/architecture/0052-editor-script-preview.md).
The retained project owner captures bounded script source with typed-path and exact
revision checks and runs client-presentation scripts in the same frozen physics
preview for Editor and terminal. Script text publication and Scene edits reject
while play is active. Preserve exact start/operation/stop replay, bounded logs,
partial-tick faults, original contextual diagnostics and reverse teardown. The
Editor Scripts tab uses exact text tokens, separate source drafts and explicit
write/reconciliation. Core's ScriptRuntime retains exclusive weak Scene ownership,
checked generations, role/phase authority and existing Scene/physics write leases.
Region metadata alone does not grant authority. Lua instruction limits do not bound
native library work. 23c adds packaged client script inspection and 23d runs the
validated client bundle in offline play.
The completed physics work is recorded in [18e](docs/handoffs/18e-editor-physics-preview.md).
Follow [ADR 0045](docs/architecture/0045-physics-foundation.md) and the
[physics-world contract](docs/physics-world.md): Jolt is a private locked Core
dependency, with one creating-thread world owner and bounded explicit stepping.
Preserve native registration leases, saved callbacks and reverse teardown.
18b adds [RigidBody settings and checked native snapshots](docs/physics-bodies.md)
under [ADR 0046](docs/architecture/0046-rigid-bodies.md). Preserve exact root/scale,
local pose and replica rejection, shared capture/history/bit-exact retry matching,
and prepared v1/v2/v3 compatibility. Native bodies retain owned entity references,
not Scene pointers; detached source changes require explicit remove/recreate.
18c's [simulation contract](docs/physics-simulation.md) and
[ADR 0047](docs/architecture/0047-fixed-step-physics.md) add conservative populated
arena admission and one weak Scene write lease. Ordinary writes reject while
leased; static reset/dynamic teleport and bounded kinematic targets use the
simulation owner. Fault after native work preserves the last complete Scene but
is not native rollback. Owned interpolation snapshots recompose render subtrees
before culling and cannot authorize picking. Native cleanup never borrows Scene.
18d's [contact contract](docs/physics-contacts.md) and
[ADR 0048](docs/architecture/0048-physics-contacts.md) add bilateral layer/mask and
trigger settings through source/history/exact retries and terminal discovery.
Native callbacks only collect bounded pairs. After a successful fixed update,
the owner publishes sorted owned enter/exit observations; no callback accesses
Scene or Lua. Sleeping is disabled, and native contact evaluation precedes final
movement. Preserve pre-native queue backpressure, faulted post-native overflow,
queued participant generations and explicit close discard accounting. Active
removal detaches through the leased Core owner; source authoring remains separate.
18e's [preview contract](docs/physics-preview.md) and
[ADR 0049](docs/architecture/0049-editor-physics-preview.md) add a frozen prepared
runtime Scene through the existing retained project owner. Human play controls
and `scene.physics` share exact scoped start/operation/stop reconciliation;
source/history/files remain separate. Preserve bounded receipts and reverse
native teardown, block source mutation during play and never use interpolated
runtime snapshots to authorize picking/gizmo commits. Inspector body/pose edits
remain one retained atomic history batch. Completed desktop evidence and remaining
manual checks are tracked under the [physics checkpoints](docs/roadmap/physics-plan.md)
and the [backlog](docs/backlog.md).
Tick frequency and collision substeps are distinct; reuse existing schedulers.
Connected acceptance follows [physics acceptance](docs/physics-acceptance.md).
18e and full REQ-18 now pass under current-machine scope; the handoff records
closure and exact native/reused coverage. Independent 16/17 UI omissions remain
in the backlog. Reuse qualified results under the testing policy.
17d connects portable gizmo/drag adapters and public terminal processes over saved
projects. The [actual acceptance procedure](docs/viewport-acceptance.md) remains
NOT_RUN until its required evidence passes; full REQ-17 stays open. Continue later
coding under the existing backlog amendment. Preserve one shared authoring owner
and explicit runtime transform authority as physics lands.
Follow [ADR 0044](docs/architecture/0044-viewport-gizmos.md) and the
[gizmo contract](docs/viewport-gizmos.md). Native axis/ring controls use 17b's
shared drag owner, actual image coordinates and fresh-press cancellation.
Optional typed transform previews recompose complete subtrees before culling;
marked snapshots retain original revisions but cannot authorize picking.
Validate extraction/packing before release, restore committed requests on cancel,
and keep new previews out of live Scene/history until one retained commit.
Close cancels transient gestures before dirty/draft decisions.
Follow [ADR 0043](docs/architecture/0043-transform-manipulation.md) and the
[manipulation contract](docs/transform-manipulation.md): cumulative local/world
math uses full parent matrices, explicit snapping and existing TRS rejection.
Drag updates use pure preview; one retained set_transform commits one history
group. Cancel never writes a stale baseline, and a rejected newest update cannot
commit an older candidate. Preserve selection/revision fences and original
uncertain-outcome reconciliation. Continue through the
[viewport checkpoints](docs/roadmap/viewport-interaction-plan.md).
17a adds display-only orbit/pan/dolly and revision-bound triangle picking from the
same RenderScene used for the viewport. Follow [ADR 0042](docs/architecture/0042-viewport-navigation-and-picking.md)
and the [navigation contract](docs/viewport-navigation.md): validate the optional
view camera before culling, retain authored-camera provenance and full affine
transforms, use actual image bounds and preserve focus/modal cancellation.
Navigation/selection must not change authored state or history.
Full REQ-17 remains NOT_RUN. 16e's headless project handoff remains recorded in its
[handoff](docs/handoffs/16e-editor-terminal-acceptance.md); remaining actual UI
acceptance follows the [procedure](docs/editor-acceptance.md) after the user
resumes manual UI testing. Full REQ-16 remains NOT_RUN under the backlog amendment.
Follow the [editor checkpoints](docs/roadmap/editor-plan.md),
[shell contract](docs/editor-shell.md), [workspace contract](docs/editor-scene-workspace.md)
the [inspector contract](docs/editor-inspector.md) and
[asset/console contract](docs/editor-assets-console.md), following
[ADR 0041](docs/architecture/0041-editor-scene-workspace.md). The native shell adapts
the existing retained authoring owner in process; display values are not another
mutable Scene. Preserve revision-bound save/discard, original publication receipts,
one writer and explicit save/close/reopen handoff. Native close cancellation lets
the UI resolve dirty state before teardown. Input/text/modal focus gates shortcuts.
ImGui belongs only to native Editor; Client GUI contracts remain engine-owned.
ScenePanel keeps bounded query observations, revision-scoped selection and original
retained mutation outcomes. The typed CPU viewport read extracts the original
retained scene with fresh client asset closures and explicit catalog inventory;
it never imports or writes source implicitly. GUI composition retains scene GPU
owners through completion and exposes only engine-owned texture choices.
Inspector drafts bind to an entity and full revision, require explicit Apply,
and never silently rebase after a selection or history change. Hierarchy,
component edits and ticket-bound undo/redo use one retained mutation path;
preserve known success if a subsequent display refresh fails. Save preserves
history and does not implicitly apply a draft.
AssetPanel retains explicit catalog/cache observations and one exact metadata
token. Drawing/listing never publishes imports or acknowledges job outcomes;
drain publishes at most one ready result and take releases a terminal slot.
Preserve last-valid output and original cancellation/publication/take receipts.
Metadata edits are outside scene undo, and unapplied drafts require explicit
close resolution. Bounded console logging cannot alter operation outcomes.
Project status observation failure marks cached state unknown while preserving
the original reply; scoped cleanup stays available. Actual UI/terminal parity
retains 16e; actual connected transform acceptance remains 17d's deferred gate.
Full REQ-16 and REQ-17 remain NOT_RUN; assignment 21 is next under the backlog amendment.

15a-15d supply the CPU `SharkAuthor` host, retained project ownership, shared
editing/persistence/imports, static deterministic runs and configured export.
`SharkAuthorClient` adds optional native capture through the same transport.
Follow [ADR 0039](docs/architecture/0039-terminal-authoring-protocol.md)
and the [protocol contract](docs/authoring-protocol.md): bounded UTF-8 framing,
truthful capabilities, one project writer and revision-bound single-use cursors.
Native handles stay private. Full REQ-15 is complete under current-machine scope;
the [terminal checkpoints](docs/roadmap/terminal-authoring-plan.md) record its gates.
**16, the human editor UI**, consumes the same services and ownership.
The [public terminal example](examples/terminal_authoring.py) creates, imports,
edits, saves/reopens, runs and optionally captures/exports a real project.
Route new writes
through the retained shared owner; request correlation is not mutation retry identity.
Preserve all three mutation outcome levels and explicit file publication/durability
receipts. Text access excludes typed catalog paths and retains exact file tokens;
discard-close requires the current revision. Asset metadata has separate bounded
exact-file tokens; catalog inventories are explicit. Imports use the existing
four-slot job service and publish only on explicit drain. Preserve terminal
outcomes until take, last-valid cache output, and cancel/join before owner release.
Run/export/capture consume this same retained owner and preserve dirty state/history.
`scene.run` is a static integrity case, not gameplay or Lua execution. Export uses
trusted startup helper paths, existing package assembly and final owner validation;
lost completion after a publish grant requires destination reconciliation. Capture
uses a separate capability-gated Client adapter, bounded raw image/depth artifacts
and explicit source versus reconstructed scene identities. CPU Tools stays independent.
Preserve connected public-process coverage and independent imported-geometry checks;
the example is not a second authoring service or a gameplay runner.
All [five rendering checkpoints](docs/roadmap/scene-rendering-plan.md) and full
REQ-13 are complete under current-machine scope. Full REQ-14 is complete under
the approved scope and [backlog amendment](docs/backlog.md). The
[export checkpoints](docs/roadmap/export-plan.md) record isolated scene packages
on both GPUs, default startup and actual F5 rejection/replacement. Extend the
existing shared owners; do not introduce a second mutation path or player protocol.
Follow [ADR 0038](docs/architecture/0038-standalone-scene-export.md) and the
[standalone export contract](docs/standalone-export.md): preserve the retained
project owner through final validation/publication, full asset notices, exact
Runtime CRT closure and Core-only startup format. Runtime package loading checks
owned file snapshots and retains its importer exclusion; CPU inspection is
portable, actual package export/launch is Windows x64. Package checks use an
initially empty external working directory per launch, record driver-created
outputs and audit observed modules. Preserve the distinction between isolated
validation-off deployment and required-validation rendering evidence.
Follow [ADR 0037](docs/architecture/0037-client-export-content.md) and the
[client export contract](docs/client-export.md): capture the startup scene and
explicit camera through CPU Tools, require fresh client-permitted mesh closures,
preserve unsaved edits/history and validate the owned candidate again before
publication. Retain bounded work, dependency attribution and the seventeenth
FeatureWorld case. Continue extending the existing packaging tools. Follow
[ADR 0032](docs/architecture/0032-render-components.md) and the
[component contract](docs/render-components.md): optional Camera/MeshRenderer share
Scene validation, authoring, history, retries and source persistence. Query their
fields explicitly. [Prepared content](docs/prepared-content.md) and
[ADR 0033](docs/architecture/0033-prepared-runtime-content.md) define Core-only
byte loading, immutable asset snapshots and reserved built-in cube/plane IDs.
Tools prepares cached glTF/captured scenes; Runtime must retain its importer
exclusion. [CPU extraction](docs/scene-rendering.md) and
[ADR 0034](docs/architecture/0034-scene-extraction.md) define revisioned owned
snapshots, full affine camera/model transforms, conservative bounds/culling and
explicit bounded local origins distinct from global cell anchors. Extraction
resolves post-load Core mesh mutations again, including hidden references.
Preserve both new 60-second families (seed 1337), existing cases/limits and the
sixteenth FeatureWorld case. [Offscreen scene rendering](docs/scene-viewport.md)
and [ADR 0035](docs/architecture/0035-offscreen-scene-viewport.md) add bounded float
packing and shared-depth draws through the existing GraphicsDevice. One target
persists across frames, resize adopts complete candidates, and failed GPU work
retains owners until drain/close. Preserve the new scene-unlit shader profile,
fixed readback limits and native resize/timeout/recording controls. CPU Tools stays
independent of Client. [Runtime scenes](docs/runtime-scenes.md) and
[ADR 0036](docs/architecture/0036-runtime-scene-launch.md) add explicit bounded
prepared-file loading, selected camera, dynamic sRGB presentation, F5 candidate
reload and actual presented capture. Preserve complete-candidate replacement,
fresh incarnations, bounded drain and seven native lifetime phases. Runtime has
no source importer or authoring UI. The existing Editor window/graphics/cube
flags remain diagnostics; `--editor` explicitly starts the new project shell.
Shared CPU services, terminal authoring and human authoring panels are implemented;
actual connected UI acceptance still retains assignment 16.

The user deferred remaining 05c work to the [nonblocking backlog](docs/backlog.md)
and authorized later development. Full REQ-05 remains NOT_RUN. Preserve historical
evidence and limits; revisit only under backlog triggers or at the user's request,
and do not repeat deferred items in routine updates/handoffs.

Completed checkpoint counts and evidence belong in their original handoffs and
receipts, not copied chronologies here. The [coverage guide](docs/coverage/README.md)
links completed owners and current mappings.

## Testing and evidence

**Read [docs/testing-policy.md](docs/testing-policy.md) before selecting verification.**
The user-approved policy supersedes older frequency, full-matrix and evidence-process
instructions in skills, roadmaps, ADRs and handoffs. Preserve behavioral requirements,
tests, fixtures, independent expected results, workloads, seeds, timeouts and
historical results. Preservation does not mean rerunning every test/profile.

Select checks by changed behavior and affected owners. Assignment closure covers
the affected subsystem's full Debug inventory, not every test in a configured
build. Bare CTest and `tools/ci.py` are for explicit whole-project or CI work.
Documentation-only work uses relevant repository/link/manifest checks and diff
review, without engine builds/tests. Reuse valid final-input results. Stop after
selected checks pass unless a change, failure or concrete concern justifies more.
Applying this policy needs no further confirmation.

Use the existing Catch2/CTest foundation and runners. New behavior families need
appropriate labels, explicit timeouts, fixed seeds and controllable clocks; avoid
arbitrary sleeps. Distinguish PASS, FAIL and NOT_RUN. Missing prerequisites and
empty selections are not passes. CPU/synthetic fixtures do not qualify GPUs or
audio. Preserve failures and investigate causes; never widen tolerances, shrink
workloads, regenerate image baselines or retry blindly to obtain green.

Use concise commands/results/logs and an existing handoff. Do not create new
per-checkpoint source-freeze ledgers, hashed-helper chains or exhaustive object
audits by default. Existing artifact integrity checks and consumed report formats
remain required; historic receipts remain unchanged. Successful negative-control
copies belong in managed scratch; retain unexpected failures, not duplicate inputs.

## Build and dependency boundaries

Follow [building](docs/building.md), [CI](docs/ci.md),
[ADR 0001](docs/architecture/0001-targets-and-boundaries.md) and
[ADR 0002](docs/architecture/0002-dependencies.md). Windows Ninja presets require
the x64 MSVC environment selected by `tools/windows_dev.ps1`:

```text
powershell -NoProfile -ExecutionPolicy Bypass -File tools/windows_dev.ps1 ctest --preset windows-debug --show-only
```

Build affected targets through the same wrapper and list the inventory before
selecting tests. Use matching configure/build/test
presets. `tools-debug` builds independent CPU Tools; `runtime-only` and
`server-only` disable tests and qualify protected build boundaries, not behavior.
Reuse canonical builds and exact offline dependency caches; never run concurrent
builds in the same directory.

Use C++20 without compiler extensions. Engine warnings are errors: MSVC uses
`/W4 /WX /permissive- /Zc:__cplusplus /utf-8`; GCC/Clang use
`-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror`. Fix causes and
scope flags to engine targets, without imposing them on vendor sources. Use the
pinned clang-format and [.clang-format](.clang-format); avoid unrelated formatting.
Only `gltf_source.cpp` uses private MSVC `/EHc-` after `/EHsc` for its bounded parser
allocation boundary.

| Target | Boundary |
| --- | --- |
| EngineCore | Shared scene/math/timing/networking and CPU contracts; no presentation/authoring dependencies |
| EngineClient / Engine | Client presentation; Engine is the client composition interface |
| SharkWayfarer | Game definitions, entry and visual equipment protocols and client state using only Core |
| SharkWayfarerClient / WayfarerConnected | Client-only HUD and local connected development presentation |
| SharkWayfarerServer | Authenticated entry, inventory, equipment, combat rules, quests, trading, parties and chat using SharkWayfarer and EngineStorage |
| WayfarerDevHost | Loopback-only disposable development world using explicit test credentials |
| EngineTools | CPU authoring and imports using Core, with private Wayfarer validation, independently buildable without Client or Editor |
| Editor | Tools and Client; adapters use shared authoring services |
| Runtime | Engine only; no Editor, Tools, ImGui/ImGuizmo, source parsers/decoders or offline shader compiler |
| EngineStorage / Server | Private SQLite belongs only to server Storage; Server uses Core/Storage without GPU/display/audio/authoring SDKs |

Never reach Tools through an Engine transitive dependency, generated header or
plugin. Keep EnTT/Jolt/NVRHI/TLS/socket details private. Public contracts use
engine-owned types; centrally configured GLM via `shark/math.hpp` and SharkMath
is the math exception. Core's exact Mbed TLS/TF-PSA inputs are private; Server adds
SQLite. Tools' JSON/cgltf/image decoders stay out of protected Runtime/Server
configure, link and package closures. Server's bootstrap CLI does not open a Store.

Add exact immutable dependency inputs, licenses, options and patches to
[dependencies.lock.json](dependencies.lock.json) before use. No floating tags,
competing resolution, hidden transitive downloads or future-subsystem stubs.
Catch2 is test-only. Native Windows presentation uses the pinned Vulkan/NVRHI
stack; Core/Server and WSL CPU clients keep native window/graphics options OFF.

## Ownership and public APIs

Follow [ADR 0005](docs/architecture/0005-simulation-and-rendering.md),
[application lifecycle](docs/application-lifecycle.md) and
[time/work](docs/time-and-work.md) before ownership or scheduling changes.
Application roots own services; scenes own entity/script/physics state; managers
own immutable assets. Prefer RAII and unique ownership. Shared asset reference
counts do not make mutation thread-safe. Unwind partial startup in reverse order.
Reuse existing clocks, distinct offline/server policies and bounded value
completion primitive; do not add a second scheduler or generic job framework.

The client main thread owns GLFW and local scene/authoring operations. Server
simulation has one writer per authoritative region, with fenced ownership and
bounded messages across regions. Workers return owned bounded values or immutable
results, never mutate registries. Physics workers never invoke Lua. Audio callbacks
do not block, allocate generally or mutate scenes. Retire GPU resources only after
submitted use completes. Use checked generational handles across mutations rather
than borrowed component pointers.

Offline time is 60 Hz; provisional authoritative server time is 20 Hz with
independent replication/presentation. Server time never pauses on client focus or
minimize and never silently drops authoritative ticks. Render callbacks cannot
grant gameplay outcomes. Keep global cell identity distinct from bounded local
origins; internal regions must not create zone breaks or duplicate authority.

Expected failures return owned `Result<T>`/`Error` with stable codes and useful
operation/entity/asset/path/request context. Follow [Core contracts](docs/core-contracts.md)
for bounded UTF-8 diagnostics, configuration, IDs and paths. Keep nonzero process
failure codes. Assertions cover programmer invariants, not external validation.
Exceptions cannot cross Lua C, worker or real-time callbacks; cleanup must not
throw. Device failures need diagnostics and bounded teardown.

Read applicable contracts before extending a domain:

| Domain | Contracts and required invariants |
| --- | --- |
| Scenes | [Scene](docs/scene-contracts.md), [transforms](docs/transforms.md), [inspection](docs/scene-inspection.md): private EnTT owner, mandatory Name/Transform, deferred queue, scoped identities, complete hierarchy validation and bounded revisioned queries |
| Authoring | [Commands](docs/authoring-commands.md), [batches](docs/authoring-transactions.md), [history](docs/authoring-history.md), [retries](docs/authoring-retries.md): one AuthoredScene owner, read-only scene borrow, expected revisions, atomic candidates, bounded history and explicit retry reconciliation |
| Source persistence | [Documents](docs/source-documents.md), [activation](docs/authored-scenes.md), [files](docs/project-files.md): incarnation-bound metadata, dirty protection, complete candidates, root/path content revisions and truthful publication/durability outcomes |
| Networking | [Transport](docs/network-transport.md), [sessions](docs/network-sessions.md), [replication](docs/network-replication.md), [interest](docs/network-interest.md): actual ready mTLS admission, session/stream fences, selected public poses, privacy and connection budgets |
| Live durability | [Store](docs/durable-store.md), [characters](docs/durable-characters.md), [transactions](docs/durable-transactions.md), [recovery](docs/durable-recovery.md), [maintenance](docs/durable-maintenance.md): trusted server state, sequenced sessions, atomic economic outcomes, timeout reconciliation and isolated restoration |
| Assets | [Identity](docs/asset-identity.md), [cache](docs/asset-import-cache.md), [jobs](docs/asset-import-jobs.md), [glTF](docs/gltf-assets.md): stable IDs, exact dependency/settings keys, bounded captured inputs, owner publication fences and last-valid output |
| Presentation | [Input](docs/input-contracts.md), [window](docs/window-lifecycle.md), [frame loop](docs/frame-loop.md), [device](docs/graphics-device.md), [presentation](docs/presentation-lifecycle.md), [shaders](docs/shader-pipeline.md), [resources](docs/gpu-resources.md): shared frame/input pump, explicit capabilities, offline shaders and bounded GPU lifetimes |

Do not expose private candidate handles or mutable invariant-fixture ports to
adapters. Check outer and nested command Results; retained mutations have three
Result levels. Extend component copying, metadata capture/restoration, exact retry
input comparison and retained charges together when fields grow. Save keeps
history; activation clears it. Recreated entities get fresh generations. Out-of-band
writes and foreign/expired retry IDs require explicit reconciliation.

CharacterAuthority keeps session/Scene admission on its owner thread while its
private worker owns Store. A timeout is not rollback: drain/take outcomes, reopen
explicitly and reconcile original operation IDs. Drain/destroy live owners before
maintenance; migration needs an exact pre-upgrade backup, and restore creates an
isolated candidate rather than authorizing stale rollback. Do not restore sessions/
connection IDs or expose mutable storage/session bypasses.

Human editor and terminal writes share schemas/services and one project owner,
or reject conflicting access. Preserve unsaved changes, common undo and explicit
retry outcomes. CPU authoring needs no editor, display, GPU, LLM SDK or MCP client;
device-dependent capture is capability-gated. Local authoring protocols are not
player protocols. Players submit bounded authenticated intents; the server owns
simulation, inventory, currency and progression. Administration is separately
authorized. Do not add premature interface stubs.

## Formats, coverage and retained storage

[ADR 0004](docs/architecture/0004-formats-and-identity.md) separates source, cooked,
authoring protocol, gameplay wire, database and Lua versions. Durable IDs,
ownership epochs, local handles and replica IDs are distinct. Authored saves do
not implement live economy durability. JSON is UTF-8 with format/schema fields;
reject unsupported versions, unknown fields outside bounded extras, duplicate
keys/IDs, nonfinite numbers and escaping paths. Public format changes need tested
migration or explicit rejection. Validate complete candidates before activation;
publish saves/imports/cooks atomically. Never serialize raw structs or handles.

Update [requirements/API coverage](docs/coverage/README.md) with behavior. Each
supported component, command and Lua entry maps to actual tests and FeatureWorld
cases or a justified external fixture. Extend real cases, independent expected
state and mappings together. Keep saved source/IDs stable; runner persistence
uses an explicit scratch parent through ProjectFiles. Map actual Lua bindings
and preserve separate network, storage, platform and GPU fixtures.
MMOWorld in M09, not Tetris or a static scene, qualifies the MMO reference module.

Follow [storage retention](docs/building.md#storage-retention). Reuse one active
build per platform/compiler/profile and canonical dependency archives. Clean
successful temporary deployments; archive older evidence with verified bytes and
original paths. Inspect references before removing inputs: old CMake caches and
helpers can depend on earlier `out/` paths. Never delete whole `out/`, build or WSL
trees by age, or discard unique failure evidence. Same-disk copies are not
independent backups.

## Repository skills and handoff

Use only the focused skill relevant to the change:

- [shark-build-test](.agents/skills/shark-build-test/SKILL.md): builds, CTest,
  sanitizers and dependency boundaries.
- [shark-renderer-validation](.agents/skills/shark-renderer-validation/SKILL.md):
  graphics behavior, readbacks and current-PC GPU evidence.
- [shark-component-api](.agents/skills/shark-component-api/SKILL.md): components,
  schemas, shared commands/Lua and FeatureWorld coverage.
- [shark-asset-import](.agents/skills/shark-asset-import/SKILL.md): bounded import,
  cache/jobs, stable identity and licensed fixtures.
- [shark-release-packaging](.agents/skills/shark-release-packaging/SKILL.md):
  protected/runtime closure, export/cooking and isolated deployment.

Skills live in `.agents/skills/<name>/SKILL.md`. Repository/contract validators
check discovery inputs, ignore boundaries and links; they do not prove a client
UI loaded a skill. The user controls committing these sources.

Update the relevant handoff with base revision, delivered behavior, changed public
contracts, selected commands/results, verified platforms, justified omissions,
coverage changes, limitations and exact next work. Do not advance past an unmet
required gate except under the user's explicit backlog amendment. End the response
with important changes, verification limits and suggested commit text.
