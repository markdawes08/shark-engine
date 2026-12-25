# 22d. Offline play acceptance

2026-12-24. Started on clean `main` at `76d5ccd` after
[22c](22c-play-controls.md). This is the final [play checkpoint](../roadmap/play-mode-plan.md).

## Delivered

[FeatureWorld](../featureworld.md) now has 22 cases. Run
`featureworld.play-lifecycle` with an explicit workspace. On a saved copy,
a scripted dynamic cube gets an unsaved rename. A failed initializer leaves
the session available for retry. Two play sessions each see the rename, reset
the body and VM, pause, advance once and return exact Start, Step and Stop
receipts. Teardown leaves zero live bodies, scripts or runtime entities.
The dirty edit, revision, history, mutation ledger and saved bytes survive.

[Connected acceptance](../play-acceptance.md) uses a separate test executable
to run the Editor adapter alongside real server movement and two TLS clients.
The server and the observer advance five times while local play advances once.
One client disconnects with an outstanding input. Its predictor suspends,
the server fences the input, and fresh login restores movement with a new
stream. The observer retains the character identity. Another correction
and snapshot arrive after the offline project closes.

The [catalog amendment](../architecture/0024-headless-scene-runner.md#22d-amendment)
adds one case to version 1. Source files, runtime and gameplay protocols are
unchanged. The manifest maps both preview and terminal play to the new case
and connected fixture. The qualification audit now includes the previously
missing post-export cases and public command and Lua mappings.

## Verification

Used the Windows developer wrapper with `cmake --build --preset windows-debug`
and `windows-release` for PlayAcceptanceTests, FeatureWorldTests and SceneRunner.
Debug also built SharkAuthor, EditorPhysicsTests and EditorGuiTests. Selected
registered names from `ctest --show-only` and used `-R`, `--no-tests=error`,
`--output-on-failure` and `--output-junit`. WSL used the retained Ubuntu
`linux-asan-ubsan` build with leak detection and a read-only source mount.
Both changed native cases have address and undefined behavior instrumentation.

| Profile | Final results by distinct test | Evidence under `out/22d-work/` |
| --- | --- | --- |
| Windows Debug | 13 passed. Boundary, timing, Editor physics and headless GUI, terminal protocol, editing and imports, play acceptance, FeatureWorld native and process, runner process, scene qualification and execution | `debug.xml`, `debug-catalog.xml`, `debug-final.xml` |
| Windows Release | 3 passed. Play acceptance and both FeatureWorld checks | `release.xml`, `release-final.xml` |
| WSL Clang ASan and UBSan | 4 passed. Play acceptance, both FeatureWorld checks and scene qualification | `wsl/tests.xml`, `wsl/recheck-tests.xml`, `wsl/final-tests.xml`, `wsl/final-instrumentation.log` |

The first Debug and WSL process checks failed on the stale Lua inventory.
The independent list now includes the existing combat rule and requires
its external fixture. Both reruns passed. The first results remain in the
original reports. The final connected runs include prediction before correction,
suspension, replica identity and scratch removal checks.

[22c](22c-play-controls.md) retains the lost-reply and shared control trace
evidence. [M04e](M04e-gameplay-acceptance.md) covers independent processes and
network faults for the unchanged gameplay owners. This checkpoint uses
headless presentation samples and the existing Editor adapter. No graphics,
packaging, shipping dependency or public example changed. Existing ignore
rules cover the generated builds, evidence and local roadmap.

## Remaining work

Automated 22d checks pass. Full REQ-22 stays NOT_RUN pending the deferred
native controls and viewport checks on both GPUs under
[BL-22C-UI-01](../backlog.md#deferred-items). Manual UI testing stays paused.
Assignment 23 is next in manifest order for input actions and a minimal
runtime HUD. Preserve the separation between local controls and live intents.
