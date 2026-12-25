# ADR 0078. One offline clock per play session

Accepted on 2026-12-24 for 22b. Updates clock ownership in
[ADR 0049](0049-editor-physics-preview.md) and extends the
[22a lifetime](0077-offline-play-lifecycle.md).

## Decision

The retained PlaySession owns one Core OfflineScheduler for its lifetime.
The Editor supplies samples and the focus or modal block flag. A terminal
can supply synthetic samples for repeatable work. Only explicit calls
advance the session. The Server keeps its own clock.

Start with a sample to run, or omit it to start paused. This preserves
existing batch clients. Route each fixed tick through the same script,
physics and contact callback. An explicit batch uses consecutive paused
single steps in one operation. A timed poll can run up to eight ticks
in one operation. Both share the same contact and script log budgets.

Pause clears elapsed time and fractions immediately. Resume anchors time
even if no frame arrived during the pause. A window block suspends the
clock independently of the requested run mode. While paused, blocked or
waiting for the first new tick, display the current pose. Interpolating
from the previous pose any sooner could move a stepped actor backwards.

## Receipts

Time, block state and controls are part of the exact operation input.
Check replay before transition eligibility. Even a zero-tick poll changes
the clock and consumes one sequence. Idle paused Editor frames send no
poll, preserving the last receipt and the inspection sequence.

Count native commits before delivering contacts. An error can therefore
leave a committed tick even if the scheduler cannot acknowledge its
callback. Preserve that progress and the original diagnostic, fault the
session and require Stop before further simulation. Retain the timing
snapshot with the receipt through Stop.

The [protocol](../physics-preview.md#offline-clock) changes are additive
in version 1. Source, prepared content and connected gameplay are unchanged.

## 22c amendment, 2026-12-24

Keep one `scene.physics` method and advertise `offline_play` in discovery.
Start, sequenced controls and Stop share synchronous completion semantics.
A receipt records the outcome and play state when the operation finished.
Status describes the current owner and the controls allowed in that mode.
A compact Stop summary keeps the final tick and shutdown counts available
after release. Exact Stop replay returns the detailed errors and logs.

Only the owner knows whether a dispatch reached publication. Report that
uncertainty on protocol errors so a rejected file read leaves editing
available. The Editor retains exact unresolved requests, including Stop,
and suppresses automatic polls until recovery. An old Start receipt
requires a matching live session before the Editor can resume control.
The added fields require no migration or new transport. See the
[recovery contract](../physics-preview.md#completion-and-recovery).
