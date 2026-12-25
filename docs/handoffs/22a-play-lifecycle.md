# 22a. Offline play session lifecycle

2026-12-24, initially clean `main` at `345b99a`. The [play mode plan](../roadmap/play-mode-plan.md)
tracks assignment 22. This checkpoint covers lifecycle and isolation.

## Delivered

[ADR 0077](../architecture/0077-offline-play-lifecycle.md) extends the existing
[shared preview](../physics-preview.md). A private PlaySession owns one
fresh runtime Scene, frozen assets, native world and client Lua runtime.
Initialization checks the complete candidate before publication. Failed
start, Stop and project teardown discard in dependency order. Explicit
Stop checks each closed owner and retains the values needed for replay
even if reply encoding fails. Lua destroy errors remain individually visible.

Protocol v1 adds `runtime_revision` to start, status and stop, initialized
`scripts` to status and `teardown` to stop. Project metadata writes and cell
export now observe the same play guard as the Editor. An explicit Save
requires the authored revision and preserves runtime isolation. There is
no apply-back operation. No file formats, runtime packages or Server
interfaces changed. Updated the existing preview and terminal coverage
mappings. The process tests use isolated FeatureWorld copies.

## Selected verification

Used `tools/windows_dev.ps1` with Windows Debug. Built SharkAuthor, Editor,
AuthoringProtocolTests, AuthoringViewportTests, EditorPhysicsTests,
EditorGuiTests and AuthoringWorldCellTests. Listed CTest inventory before
running filtered selections with `--output-on-failure --no-tests=error`.
The retained WSL Ubuntu Clang ASan and UBSan build used leak detection.
Local commands, inventories and results are under `out/22a-work/`.

| Selection | Result | JUnit |
| --- | --- | --- |
| Windows protocol, viewport and protocol, edit and import subprocesses | 5/5 in 11.96 s | `debug-tools.xml` |
| Windows Editor physics, headless GUI adapter and cell authoring | 3/3 in 7.06 s | `debug-editor.xml` |
| WSL Editor physics, edit and import subprocesses | 3/3 in 4.95 s | `wsl/tests.xml` |
| Editing process after adding discovery and explicit Save assertions | Windows 1/1 in 4.30 s and WSL 1/1 in 2.39 s | `debug-save.xml`, `wsl-save/tests.xml` |

Repeated play restored the initial pose, zero velocity, contact observations
and per-VM counter. The prior viewport snapshot remained readable and its
session could no longer request a new view. Tests preserved dirty edits,
history, mutation receipts and saved bytes. After simulation moved an actor
and detached its body, Save rejected the runtime revision. Saving with the
authored revision wrote the edited name, original position and body.
Failed initialization preserved the previous status. A throwing destroy
callback still allowed the next callback and verified cleanup. Replaying
Stop returned the same diagnostics. Native close failures were not injected.

Reviewed `.gitignore`. Existing rules cover builds, scratch projects and
local evidence. No manual UI interaction took place under the current pause.
No graphics or connected Server behavior changed.

## Next

22b shares offline timing and pause, resume and single-step decisions.
Keep existing batched physics operations and replay behavior. The Editor
still drives its own OfflineScheduler in 22a. 22c covers shared controls
and 22d covers FeatureWorld and connected acceptance. Full REQ-22 remains
NOT_RUN.
