# Assignment 23. Game input and a minimal Runtime HUD

Start from [offline play](play-mode-plan.md) and the [raw input pump](../frame-loop.md).
Use one action contract for human and terminal development. Keep player input
separate from authority under the [MMORPG plan](mmorpg-plan.md).

| Checkpoint | Scope |
| --- | --- |
| [23a](../handoffs/23a-input-actions.md) | Named digital actions, configurable keyboard and mouse bindings, deterministic injection, replay and fixed tick behavior. |
| [23b](../handoffs/23b-play-input.md) | Focused Editor play, terminal discovery and injection, Lua fixed tick reads, pause, step, cancellation and exact retries. Native focus checks remain in [BL-23B-UI-01](../backlog.md#deferred-items). |
| [23c](../handoffs/23c-client-script-packages.md) | Package enabled client scripts with explicit metadata, version and revision checks. Runtime validates the exact dependencies during inspection. |
| [23d](../handoffs/23d-packaged-runtime-play.md) | Run packaged client scripts through shared offline simulation. Replay the same input in Editor and Runtime. Native controls remain in [BL-23D-UI-01](../backlog.md#deferred-items). |
| [23e](../handoffs/23e-play-hud.md) | [Play HUD](../play-hud.md) for score, pause, restart and game over. Shared Editor and Runtime layout, client Lua, terminal observations and licensed bitmap font. |
| [23f](../handoffs/23f-input-hud-acceptance.md) | Nine ticks across Editor, Runtime and the terminal protocol. Repeated play, focus isolation, live resizing, isolated export, font notices and dependency checks passed. |

Follow the [testing policy](../testing-policy.md) and [human and terminal plan](human-agent-plan.md).
All six checkpoints have automated evidence. Full REQ-23 stays NOT_RUN while
manual UI testing is paused. [BL-23B-UI-01, BL-23D-UI-01 and BL-23E-UI-01](../backlog.md#deferred-items)
cover native input, reload and HUD readability. Assignment 24 adds audio
components and script control. M07 owns the broader RPG interface.
