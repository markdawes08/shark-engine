# M07g. Wayfarer party and chat

2026-12-26. Started on clean `main` at `3f51ce8`, after
[M07f](M07f-wayfarer-trade.md). See
[ADR 0096](../architecture/0096-wayfarer-social.md),
the [social contract](../wayfarer-social.md) and the
[M07 plan](../roadmap/reference-game-plan.md).

## Delivered

The regional game host owns bounded parties. A leader invites an
authenticated player, who accepts through their own session. Membership
survives a co-located handoff and reconnect. Invitations bind to the
invitee's session and life. Leaders can leave, with leadership passing to
the next member. The trusted host can forget an abandoned party after
checking that regional execution is active.

Party-only chat uses the existing session command sequence. It validates
both connections, limits text and sender rate, and rechecks both sessions
and the party revision before delivery. Queues and rate windows are bounded.
Messages from an old session or an earlier party revision cannot be delivered
after reconnect or leave and rejoin.

The [manifest](../coverage/requirements.json) maps the party and chat
features and their commands to the connected fixture. Player wire messages,
UI and persistence are outside this checkpoint. The owner must retain the
party and chat services across a co-located cut. A process restart discards
their in-memory state.

## Verification

The Windows Debug selection passed 7/7 in 22.54 s
(`out/M07g-work/regression.xml`). It covered the social case, authenticated
entry, trade, region transfer, dependency boundary and scene qualification.
The updated social fixture passed again in Windows Debug
(`out/M07g-work/final-social.xml`). It covers two real local TLS peers,
handoff freeze and continuity, invitation reconnect, leader succession,
abandoned-party cleanup, malformed and excessive text, flood rejection,
leave and rejoin, reconnect and rate-window retention.

The retained WSL2 Ubuntu ASan/UBSan selection passed 6/6 in 13.16 s
(`out/M07g-work/wsl-checked/tests.xml`), covering the same portable
server path.
The initial social fixture passed on both systems. A later formatting pass
reordered dependent fixture includes and caused a compile failure on both
compilers. The corrected explicit order is retained and rebuilt.

This is a two-player co-located test, not a separate-process gameplay or
full-client acceptance. Graphics, manual UI and audible checks were outside
this server change. Existing ignore rules cover generated results.

## Next

M07h adds a connected HUD for health, targets, actions, quest progress and
recovery. Preserve the distinction between pending input and confirmed
server state. Full REQ-M07 remains NOT_RUN.
