# Named input actions

A game declares digital actions such as `move.forward`, `jump` and `interact`.
The Client maps physical controls to those names. Headless hosts can supply
the names directly. Both paths yield the same owned `ActionFrame` for a
simulation tick. [ADR 0079](architecture/0079-input-actions.md) records the
boundary.

## Inject or replay in Core

Include `shark/input_actions.hpp`. Call `InputActions::create(names, first_tick)`
once per stream. The catalog owns 1 to 64 unique case-sensitive names, each
1 to 64 ASCII letters, digits, dots, underscores or hyphens. `names()` borrows
the sorted catalog. `find(name)` on a frame returns the state by value. A
missing name returns an empty optional, distinct from an inactive action.

Call `inject(tick, events)` once for each executed fixed tick, starting at
`first_tick` (default zero). The clock belongs to the host. An empty tick
holds the previous levels and clears all interval flags. Up to 256 changes per batch
apply in caller order. Event names are borrowed for the call.

| Change | Effect within this tick |
| --- | --- |
| `press` | Set held. Mark pressed only on an up to down transition. |
| `repeat` | Require held. Mark repeated without adding a press. |
| `release` | Clear held. Mark released only on a down to up transition. |
| `hold` | Synchronize a down level without a press, including after a paused interval. |

Flags coalesce. A quick tap has both edges and ends up. A release followed by
a fresh press has both edges and ends down. Unknown IDs, invalid transitions,
oversized batches, repeated or skipped ticks and counter exhaustion reject
the entire call. `UINT64_MAX` is reserved as the exhausted next tick.

If several captures arrive before a tick, call `stage(events)` on each.
Staging updates a single candidate frame without advancing the clock or
changing the committed `held(name)` result. `inject` folds any final batch
into the candidate and commits it. Failed batches leave prior changes intact.
`cancel_pending()` drops the candidate and queues releases for committed
holds. Calling it twice before a tick has the same effect. Replay rejects
while input is pending.

Retain the returned frames to record a run. The host controls how many frames
to keep. Supply each to `replay(frame)` on an independent stream, and consume
the frame only on success. Replay requires the next tick, the same names
regardless of declaration order and the same starting held levels. It advances
the held state for subsequent ticks. Frames own their catalog and remain
readable after the source stream is destroyed or rebound. There is no file
format or network message in 23a.

## Map controls in Client

Include `shark/client/action_bindings.hpp`. Supply the catalog and an array
of `ActionBinding` pairs to `ActionBindings::create`. Each valid keyboard key
or mouse button can map to one action. An action may have several alternatives
or be unbound. `action_for` inspects the current binding. `rebind` validates
and replaces the whole table between ticks. Invalid IDs or duplicate controls
leave the previous table intact. An empty table unbinds every control.

Call `resolve(tick, input)` with the consumed [fixed tick snapshot](frame-loop.md).
Zero-tick frames buffer in the existing frame loop. Later catch-up ticks see
only held levels. Avoid submitting the presentation copy a second time.
A mapping change applies to the next consumed snapshot. A changed control that
was down at the last resolved tick stays suppressed until release. If no other
binding sustains the old action, it releases on the next tick.

- Holding either alternative keeps the action down. Pressing another alternative
  or releasing just one does not retrigger it. A handoff between controls in one
  capture counts as continuous because raw snapshots carry no cross-key order.
- Releasing and pressing the same held control again preserves both edges unless
  another continuously held alternative sustains the action.
- Focus loss ends the previous hold. Unfocused samples ignore positive input.
  A fresh press after regain survives in the same snapshot. Manual pause can
  leave a held level without a pressed edge.
- Resolve against trusted [InputState](input-contracts.md) snapshots on the
  serialized owner. Rejected ticks leave the binding state and prior levels intact.

For an external scheduler, use `sample(input)` on a separate binding map
and submit its ordered changes to the tick owner. Event names borrow the
map's catalog. Copy the names before retaining a request. Sampling and
fixed-tick resolution are mutually exclusive on one map. Discard the
capture map when the session changes, capture is cancelled or a dispatch
fails. Seed a new unbound map before rebinding to suppress existing holds.

## Editor play

Click inside the running game image to focus it. The focus click does
not trigger primary. Release keys held on entry before using them.
Press Escape or leave the image to give up control. Play can continue
while unfocused. Text fields, modal controls and Editor shortcuts take
precedence. Tab, Ctrl, Alt, the system key, right or middle mouse and
ambiguous pointer events also release control. Refocus with a new click.
To move the view, release gameplay focus and begin a fresh drag.

| Control | Action |
| --- | --- |
| W, A, S, D | `move.forward`, `move.left`, `move.backward`, `move.right` |
| Space | `jump` |
| E | `interact` |
| Left mouse | `primary` |
| R | `restart` |

These names are inputs for scripts. The engine assigns no game behavior
to them. [Terminal play](physics-preview.md#play-input) uses the same
defaults or an explicit catalog, with deterministic changes on polls and
steps. See [ADR 0080](architecture/0080-play-input.md).

## Packaged Runtime

[Runtime play](runtime-scenes.md#packaged-play) uses the same table.
`ActionBindings::for_play(entry)` starts from the controls already down
in the entry snapshot and suppresses them until release. Editor samples
changes for the retained play operation. Runtime resolves the same bindings
once per consumed tick. Only a new press can start an action held across
a package reload. F5 reloads the package, F6 toggles pause and F7 steps
while paused. R is a script input and has no built-in reload behavior.

## Scope

`featureworld.input-actions` uses a four-tick recording on a prepared scene.
`shark.core.input-actions` and `shark.client.input` exercise the public APIs.
The [Lua callback](script-runtime.md#reading-actions) observes each fixed tick.
Online hosts must translate local actions into existing validated intents.
Input frames cannot authorize a world mutation, award a result or control the
server clock.
