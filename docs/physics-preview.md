# Shared physics preview

[Offline audio](audio-play.md) shares the session's play clock. A complete
audio tick advances 800 frames. Status, retries and paused polls preserve
the last observation. Stop releases the session's sounds.

[22a](architecture/0077-offline-play-lifecycle.md) uses this owner for
[offline play](roadmap/play-mode-plan.md). The terminal and Editor share
one session per open project. [22d acceptance](play-acceptance.md) checks
restart and source preservation. The server clock, prediction and replica
stream continue independently through local pause, step and teardown.

[20d physics inspection and debug display](physics-debug-inspection.md) extends this same preview with fenced body and spatial observations.

[ADR 0049](architecture/0049-editor-physics-preview.md) connects the native
Editor and public terminal to one retained CPU preview inside the existing
project owner. `scene.run` remains static integrity checking. Preview implements
fixed-step rigid-body simulation and, from 19d, client-presentation Lua.
It does not execute server gameplay.

[23d](architecture/0082-packaged-runtime-play.md) moves the prepared scene,
physics and client Lua lifecycle into Core's `OfflineSimulation`. Preview
retains the project, frozen source revisions, action catalog, clock, debug
queries and operation receipts. [Packaged Runtime](runtime-scenes.md#packaged-play)
creates a separate simulation from the validated startup bundle.

## Source and runtime ownership

Start requires the project's declared startup Scene, an exact source revision,
an explicit Camera and a client target. It reuses current export preparation: all visible or hidden mesh references require
built-ins or fresh client-permitted imported assets and explicit catalog inventory.
Preparation never imports implicitly. Enabled scripts are read through the same
project owner with typed-path exclusion, bounded snapshots and exact source revision
rechecks before start. The runtime uses the captured script text until Stop.
Complete prepared bytes and immutable mesh assets load into a fresh Core
Scene. Bodies are created before one simulation lease is acquired.
The owner verifies that simulation is at tick zero, all bodies are present
and all enabled scripts initialized against this Scene. Failed admission
discards the candidate without changing source or advancing the generation.

Only one preview may be active. Scene edits, pure authoring preview, reload,
script writes, prefab writes and instantiation, asset metadata writes and
world-cell export reject until Stop. Rejection preserves write tokens.
Source reads and explicit Save remain available. Save takes the authored
revision and writes the authored state, including edits present before Play.
Runtime steps leave authored transforms, revision, dirty state, history and
files unchanged.
Runtime body removal detaches RigidBody but preserves the visual entity. Stop
discards runtime state; starting again reconstructs the authored bodies and poses.
There is no merge or apply-play-changes operation. Closing the project destroys
the preview before assets, authored state and the exclusive project writer.

The fixed offline profile is 60 Hz, one collision substep, 128 bodies, 512 native
body pairs, 256 contact constraints, 64 observed contact pairs and 128 queued
events. Script callbacks run on the owner thread before each physics step:
`on_update` followed by `on_fixed_update`, with a zero-based tick and
`1/60`-second delta available through `shark.time`. The update phase observes the last completed
fixed tick (initially zero); the fixed phase observes the tick being stepped.
These are deterministic preview ticks, not render-frame callbacks.
Existing conservative arena admission still applies; these individual
limits do not promise every worst-case combination is admitted. An operation advances
up to eight ticks and retains at most 1024 owned contact observations. Each successful
tick drains events on the owner thread and delivers checked Lua contact callbacks. Callback failures retain consumed observations in the same receipt. A fault is not native rollback; the
receipt preserves completed ticks, earlier events and the original error.

## Terminal operations

Discovery advertises `offline_play`, `input_actions`, `physics_preview` and `script_preview` on one method,
`scene.physics`. Its `params` object requires `op` and rejects unknown fields.
64-bit counters use canonical unsigned decimal strings; UUIDs are engine-owned
stable identity values. No Jolt type or native body handle is exposed.

| `op` | Other parameters | Result / fence |
| --- | --- | --- |
| `status` | None | Owner scope, preview generation, active session/source revision/tick, next sequence, current `play_state`, `available_controls`, counts, limits and retained receipts |
| `start` | `owner_scope`, `expected_generation`, `expected_revision`, `camera`, `target: {id, side:"client"}`, optional `now_ns` and `action_names` | Checks the owner, generation and source revision. Returns a fresh `session_id`, generation, source revision, tick `"0"` and next sequence `"1"`. |
| `pause` / `resume` | `session_id`, `sequence`, `expected_tick`, `now_ns` | Change between running and paused without advancing a tick. |
| `poll` | Same four fields plus boolean `blocked`, optional `input` and `cancel_input` | Sample the offline clock. Executes zero to eight ticks. |
| `single_step` | `session_id`, `sequence`, `expected_tick`, `now_ns`, optional `input` | Execute one paused tick and stay paused. |
| `step` | `session_id`, `sequence`, `expected_tick`, integer `ticks` 1..8, optional `input` | Execute the requested paused batch in one operation with one receipt. |
| `remove` | `session_id`, `sequence`, `expected_tick`, `entity_id` | While paused, remove the runtime body and report exits without advancing a tick. |
| `query` | `session_id`, `expected_tick`, optional integer `offset`/`limit` | Exact tick; bounded current entity values including body settings, with `next_offset` and `complete`; limit 1..128, default 64 |
| `stop` | `session_id` | Exact active scope. Returns the final tick, runtime revision and checked teardown result. |

Start reports both the captured `source_revision` and the initial
`runtime_revision`. Status reports the current pair and the initialized
script count in `scripts`. When inactive the revisions are null and the
script, body and entity counts are zero. Each new run uses a fresh
`scene_instance` for its runtime. Only the authored revision can authorize
edits and Save. Keep using the session, tick and sequence for runtime work.

Start retains its original exact input and receipt. Repeating that start returns
the original receipt even after Stop; it cannot revive a stopped runtime. A new
start needs the latest observed generation and receives a fresh session UUID.
An old authored owner scope rejects across project close/reopen.

All clock controls, batches and removals share one consecutive sequence.
Every accepted operation consumes a sequence, even a zero-tick poll. A
rejected transition leaves both clock and sequence unchanged. One last
immutable operation is retained. Exact replay returns the original receipt
and events without repeating native work. Changed input under the same
sequence, expired sequences, gaps and stale expected ticks reject.
Observe `status.last_operation` after a lost reply and reconcile the original
identity. A serialized `success:false` is a known retained operation outcome,
including any partial tick progress and script observations. Do not replace it with a fresh operation
under an assumed rollback. A faulted preview permits status/query/stop, not more
steps. Stop replay is safe while inactive; an old stop cannot stop a newer session.

Start, operation and stop receipts include bounded `script_logs` entries with owned
`entity_id`, `phase`, decimal `tick` and `message`. Start captures load/init.
An operation captures logs across all its fixed ticks and contacts. Stop captures
destroy. The queue is bounded to 256 entries and 64 KiB of message bytes per
operation, with 256 bytes per message. Overflow faults the preview and the
receipt preserves prior completed ticks and queued logs. Script errors carry the
source path and entity. A failed start publishes no session.

Stop captures the final runtime revision before discard. Its `teardown`
object reports `scripts_closed`, `physics_closed`, `scene_closed` and the
first available cleanup `error` or null. All three checks must pass for
`success:true`. Scripts release their initialized VMs, physics releases
its simulation lease, bodies, pairs and events, then the runtime Scene
releases its entities and queued mutations. If a check fails, cleanup
continues and the session still becomes inactive. Inspect `script_errors`
and `script_discarded` separately for destroy callback failures even when
all owners closed. Exact Stop replay returns the original observations
without rerunning callbacks. Project close and EOF use the same cleanup
order without publishing a separate Stop receipt.

Events have sequence, tick, enter/exit phase, simulation/body_removed cause and
two owned `{entity_id,is_trigger}` participants scoped by the enclosing preview
session. They are observations at the existing native contact stage, before final
integration, not gameplay callbacks or geometric queries of final poses.

## Play HUD

Read `hud` on Start, status and sequenced operation receipts. The
[HUD contract](play-hud.md#terminal) defines the score and three labels,
manual pause, exact replay and Stop. Editor play renders these same values
inside the viewport. They do not affect scene history, picking or the clock.

## Play input

Read `offline_play.default_action_names` in the method descriptor. Start
with those defaults or provide `action_names` with 1 to 64 unique names
under the [action contract](input-actions.md). Start and status report the
sorted catalog. Idle status reports an empty list. A new session starts
with every action up.

On a running unblocked poll or a paused step, supply up to 256 ordered
changes. For example, a tap at 17 ms can use this poll with the session
ID from Start and the current sequence and tick.

```json
{
  "op": "poll",
  "session_id": "b7cfa9a0-6ea7-4f2c-8abc-d92930f8fdaa",
  "sequence": "1",
  "expected_tick": "0",
  "now_ns": "17000000",
  "blocked": false,
  "input": [{"action":"jump","edge":"press"},{"action":"jump","edge":"release"}]
}
```

Use `hold` to set a down level silently or `repeat` to mark an already held
action. A zero-tick poll accumulates changes. The next executed tick sees
both edges of the tap. Subsequent ticks see only the resulting level.
Paused steps can set or release levels just like timed ticks. Only client
[`on_fixed_update`](script-runtime.md#reading-actions) sees the frame.

Pause, a blocked poll or a poll with `cancel_input: true` drops unconsumed
changes and queues one release per committed hold. Cancellation alone
leaves the play clock running. Omit `input` when cancelling, blocked or
polling a paused session. A malformed batch leaves the sequence and pending
input intact. For uncertain replies retry the entire original request,
including its input array in the original order.

## Completion and recovery

Use one persistent SharkAuthor process with the project open. Find
`scene.physics` in `protocol.discover`. Its `offline_play` entry describes
the clock and completion policy. Read `status` before starting. The
`available_controls` list reports which operations the **current mode**
allows. Camera, revision, asset, body and sequence checks still apply.

| `play_state` | Controls |
| --- | --- |
| `edit` | Start a fresh session. |
| `running` or `blocked` | Poll, pause or stop. A blocked session has suspended its clock. |
| `paused` | Poll, resume, single step, batch step, remove a runtime body or stop. |
| `faulted` | Stop. Inspect the error and completed ticks in `last_operation` first. |

Start, sequenced operations and Stop finish synchronously. Read `op`,
`completed`, `success`, `play_state` and `tick` from the receipt.
`completed: true` means the outcome is final, including a failure with
partial progress. A receipt describes the original operation. Only
`status` reports current state.

For example, start with `now_ns` set to `"0"`, pause at `"25000000"`
and issue `single_step` at `"2000000000"`. With no intervening poll,
the three receipts report ticks 0, 0 and 1. Copy the prior receipt's
`session_id`, `next_sequence` and `tick` into the next control's
`session_id`, `sequence` and `expected_tick`. Stop needs only that
session ID. The [shared trace](../tests/fixtures/play_controls.json)
also covers timed polls, blocking and resume.

- A dispatched RPC error with `error.data.outcome_may_have_changed: false`
  rejected this request. Correct the input and observe the current state.
- For a lost reply, a true flag or an unknown outcome, retain the exact
  original input. Check status and replay that input on the same owner
  before sending another control. Never infer success from the tick alone.
- After Stop, status reports `edit`, tick zero and a compact `last_stop`
  with the original session, final tick, success, script error count and
  discarded callback count. Repeat that Stop for the full teardown
  diagnostics. A new Start clears the summary. A closed project loses
  all ephemeral play receipts.

## Offline clock

A start with `now_ns` runs from that sample. Without a sample, play starts
paused at zero so existing callers can issue `step` or `remove` immediately.
Supply nanoseconds from one monotonic clock as canonical decimal strings
from `"0"` through `"9223372036854775807"`. A terminal can choose a
synthetic clock. No background thread advances the session.

[One OfflineScheduler](architecture/0078-offline-play-timing.md) drives
both adapters at 60 Hz. A running poll admits up to 250 ms, executes up to
eight ticks and discards additional whole ticks. Regressing samples admit
zero time and preserve the highest observed sample. Pause clears the
fraction immediately. Resume takes a fresh anchor, even without a poll
between the two controls. A blocked poll suspends time without changing
the requested run mode. The first unblocked poll also resets the anchor.
Explicit paused steps run the same fixed callbacks, regardless of elapsed
time. These controls have no path to a connected Server.

Start, active status and operation receipts include `timing` with
`running`, `blocked`, the highest `now_ns` and viewport `alpha`. Inactive
status returns null for `timing`. Alpha stays at 1 during pause, a block
and until the first new tick. This holds the current pose across resume.
Each sequenced receipt names its `op` and reports native ticks committed
in `executed`, including a tick whose subsequent contact callback failed.
A completed scheduler pass reports `discarded` whole ticks and
`clamped_delta` for a regressing or oversized sample. Both fields are
null for removals and incomplete passes. Replay the exact original sample
and block flag along with the operation identity.

## Human controls and rendering

The Editor Scripts tab opens or creates a bounded source draft through the
shared text methods. Write uses its exact revision token; conflicts preserve the
draft, and an uncertain outcome needs explicit reconciliation or discard. New
files require an existing parent directory and create-only publication. Scene
Save and undo do not write the draft. A draft must be written or discarded
before Play or project close; source writes are unavailable while play is active.

The inspector exposes all eleven existing RigidBody fields through typed drafts
and the retained shared batch owner. Body removal precedes transform changes
when needed so intermediate constraints cannot prevent a valid final edit; the
final body is validated in that same atomic history group. Invalid edits retain
the draft and leave source/history unchanged.

Choose **View through camera** on an authored camera, then **Play**.
[Click the runtime image](input-actions.md#editor-play) to take control.
**Pause** enables **Step one tick** and runtime body removal. **Resume**
returns to timed play. **Stop** shows the final tick and any shutdown
warnings. Open **Script output** for callback diagnostics. If a reply is
uncertain, **Recover play result** retries the retained operation.
A failed start before publication leaves the project available for fixes.

The Editor polls after laying out the viewport so focus and hit testing
use the current image. The displayed pose and tick reflect the preceding
completed poll. Start and Resume keep their own receipts on the control
frame. The controller supplies samples and focus, modal or minimize blocks.
It retains display observations and exact unresolved input. Idle paused frames preserve the last receipt and any inspection
results. Ambiguous completion stops new polls until original-input
reconciliation or scoped Stop. After recovering a running receipt the
Editor sends Pause at the current sample. A known script fault
retains its original path, entity and traceback until Stop or a new operation;
subsequent display frames do not replace it with a generic error.

Typed viewport requests can select `physics_session` and `physics_alpha`.
Extraction uses its frozen assets and interpolated runtime poses before subtree
bounds/culling. The source revision/camera/target must match the preview's capture.
Snapshots carry a fresh runtime incarnation and physics tick marker; picking and
authoring gizmos cannot use them as source authority. Returned immutable render
assets remain owned through GPU completion even if the preview stops first.

CPU shared-owner/adapter and public-process fixtures establish protocol,
isolation, retries and lifetime behavior. Actual motion/input/focus/rendering and
bidirectional human/terminal saved-project checks follow
[physics acceptance](physics-acceptance.md) on both current-PC GPUs.
