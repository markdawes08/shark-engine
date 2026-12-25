# Assignment 23. Game input and a minimal Runtime HUD

Start from [offline play](play-mode-plan.md) and the [raw input pump](../frame-loop.md).
Use one action contract for human and terminal development. Keep player input
separate from authority under the [MMORPG plan](mmorpg-plan.md).

| Checkpoint | Scope |
| --- | --- |
| [23a](../handoffs/23a-input-actions.md) | Named digital actions, configurable keyboard and mouse bindings, deterministic injection, replay and fixed tick behavior. |
| [23b](../handoffs/23b-play-input.md) | Focused Editor play, terminal discovery and injection, Lua fixed tick reads, pause, step, cancellation and exact retries. Native focus checks remain in [BL-23B-UI-01](../backlog.md#deferred-items). |
| 23c | Capture and package the supported client script dependencies. Check identity, version, bounds, missing or stale sources and target side. Preserve the existing rejection of unsupported script launches until Runtime can execute them. |
| 23d | Load validated packaged scripts and drive Runtime gameplay with the same actions, fixed callbacks and teardown semantics. Exercise recorded input parity with Editor play and headless tests. |
| 23e | Render score, pause, restart and game-over text with resize-aware layout. Include licensed font sources, provenance and notices. Expose the minimal HUD to scripts and terminal development. Keep Runtime free of Editor UI dependencies. |
| 23f | Check the same recorded gameplay across hosts, focus isolation, repeated play, resizing and an isolated exported HUD. Verify font notices and Runtime dependencies. |

Follow the [testing policy](../testing-policy.md) and [human and terminal plan](human-agent-plan.md).
Manual UI testing remains paused. Record outstanding native checks in the
[backlog](../backlog.md#deferred-items) when they become applicable. M07
owns the broader RPG interface. Full REQ-23 remains NOT_RUN.
