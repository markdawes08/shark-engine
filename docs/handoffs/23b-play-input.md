# 23b. Focused play input

2026-12-25. Started on clean `main` at `bc81e99`, after
[23a](23a-input-actions.md). Second of the [six input and HUD checkpoints](../roadmap/input-hud-plan.md).

## Delivered

[ADR 0080](../architecture/0080-play-input.md) records the ownership and
compatibility decision. The [action stream](../input-actions.md) folds
captures into one pending frame until the play scheduler executes a tick.
Client bindings can sample changes for this external clock. Cancellation
discards pending changes and releases committed holds once.

Click the running image to take control. The first click and controls
already down are suppressed. Leaving the image, switching focus, text input,
modifiers, modal controls and pause relinquish capture. Escape returns to
Editor controls. A fresh click is required to reenter. Polling follows
layout so the current image controls focus. The screen shows the preceding
completed poll. The session status is current when the draw returns.

[Terminal play](../physics-preview.md#play-input) advertises `input_actions`,
the default catalog and the request schema. Start can override the catalog.
Poll and explicit steps can include ordered changes. The retained request
owns those changes for exact retries. The [Lua v1 addition](../script-runtime.md#reading-actions)
returns a copy of the named action to client fixed callbacks only.
The existing FeatureWorld recording now checks Lua observations alongside
the independent cube positions. Coverage maps the new binding to that case.
No source, cooked package, network or server authority change.

## Verification

Used `tools/windows_dev.ps1` with `cmake --build --preset windows-debug`
for Tests, CoreLuaTests, ScriptRuntimeTests, RuntimeSpawnTests, Editor,
EditorGuiTests, EditorPhysicsTests, AuthoringProtocolTests, FeatureWorldTests,
SharkAuthor, SceneRunner and PlayAcceptanceTests. The retained WSL Ubuntu
`linux-asan-ubsan` build ran the portable subset with leak detection.
Selected CTest names from `--show-only` using `-R`, `--no-tests=error`,
`--output-on-failure` and `--output-junit`. Evidence is under `out/23b-work/`.

| Profile | Results | JUnit |
| --- | --- | --- |
| Windows Debug | 17/17 in 61.09 s. Core actions, Lua, scripts, spawning, combat rules, Client input and frame, Editor physics, Server play acceptance, FeatureWorld and process, scene qualification, authoring protocol and three subprocess suites, dependency boundary | `debug.xml` |
| Windows Debug | 1/1 in 5.65 s. Headless ImGui adapter with keyboard navigation, explicit time, focus transitions, text capture, primary and jump through Lua | `gui-keyboard.xml` |
| WSL Clang ASan and UBSan | 10/10 in 10.57 s. Core actions, Lua, scripts, Client input and frame, Editor physics, FeatureWorld, authoring protocol and editing subprocesses, dependency boundary | `wsl/tests.xml` |

The GUI check first passed in 5.13 s (`gui.xml`). The final run above
enabled the shell's keyboard navigation setting and exercised Space during
text capture. The Editor controller fixture also drops a step reply and
changes the caller's input buffer before reconciliation. The terminal
fixture checks rejected requests, zero and multiple ticks, pause, block,
input cancellation and repeated receipts.

Contract, repository, C++ formatting and whitespace checks passed.
Existing ignore rules cover builds, evidence and the local roadmap.
Manual desktop interaction stays NOT_RUN under [BL-23B-UI-01](../backlog.md#deferred-items).
This checkpoint changes no GPU pipeline or export path. Release, exported
gameplay and full REQ-23 remain NOT_RUN.

## Next

23c captures and packages supported client script dependencies. Validate
identity, target, bounds and version. Reject missing or stale sources.
Keep unsupported Runtime launches rejected until 23d integrates execution.
