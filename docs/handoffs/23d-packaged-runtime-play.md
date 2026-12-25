# 23d. Packaged Runtime play

2026-12-25. Started on clean `main` at `5a4726a`, after
[23c](23c-client-script-packages.md). Fourth of the [input and HUD checkpoints](../roadmap/input-hud-plan.md).

## Delivered

[RuntimePlay](../runtime-scenes.md#packaged-play) starts enabled client scripts
from a validated startup v2 package. [ADR 0082](../architecture/0082-packaged-runtime-play.md)
moves the prepared scene, physics and client Lua lifecycle shared with
Editor and terminal play into Core. The hosts retain their own clocks and
input admission. Preview retains the project, revisions and retry receipts.
Runtime uses the [same bindings](../input-actions.md#packaged-runtime) and
presents the latest committed pose after a batch of ticks.

Package inspection remains inert. Loose scripted scenes reject. Packages
without enabled scripts retain static presentation. No format, dependency
or ignore rule change was needed. Manual UI stays paused.

## Verification

Used `tools/windows_dev.ps1` with the Windows Debug build, the protected
`runtime-only` Release Runtime and the existing WSL Ubuntu Clang
`linux-asan-ubsan` build with leak detection. Selected CTests by name with
`-R`, `--no-tests=error`, `--output-on-failure` and `--output-junit`.
Local evidence is under `out/23d-work/`.

| Profile | Results | Evidence |
| --- | --- | --- |
| Windows Debug | 20/20 in 79.74 s. Core Lua and input, Client frames, scene and package, headless Editor, FeatureWorld, authoring and export processes, packaging, Server play and dependency boundary | `debug.xml` |
| WSL sanitizers | 9/9 in 7.74 s. Scripts, input, frames, Editor physics, package, launch, terminal editing and boundary | `wsl/tests.xml` |
| Windows final checks | 9/9 in 27.01 s. Editor physics, Server play, FeatureWorld, package, scene launch, Runtime CLI, scene qualification, terminal editing and header boundary | `final.xml` |
| WSL final checks | 4/4 in 3.78 s. Editor physics, package, scene launch and terminal editing | `wsl-final/tests.xml` |

`shark.editor.physics` stages a game and drives the Editor play adapter
and Runtime package with the same five snapshots. Space press, hold,
repeat, release and a mouse tap produced scores 11, 12, 15, 118, 118.
The tap depended on a trigger callback. Body positions and final score
matched, with unchanged authored state. `shark.client.prepared-package`
also exercises rejected frames, wrong-thread calls, pause, step, focus loss,
catch-up, initialization and tick faults, held controls and repeated stop.

## Release package

Exported a temporary FeatureWorld copy with a dynamic cube, ground, camera,
client controller and MIT notice through `tools/package_runtime.py export`.
Lua checked physics during init and destroy, tick order and action access.
Removed the temporary source project. The manifest SHA-256 was
`7df4693b795a972d40e07354e533a7f8523b5374e8e0bab20ce92818dc424f63`.
The standard-user deployment check relocated the package outside the
checkout to a path with spaces and Unicode. Inspection, both two-frame
launches with validation off and observed module checks passed.
See `export.json`, `manifest.json`, `deployment-token.json` and `isolated/summary.json`.

Separate automated runs used the same Release export with required
validation, one GPU at a time, four frames each. The 160 by 120 request
produced a 240 by 180 framebuffer. Three initial entities and a single
changing pose let this fixture infer ticks from scene revision minus three.
Before ground contact the expected cube center was
`y = 1 - 9.81 * n * (n + 1) / 7200`, with front depth 0.1875.

| GPU | Driver | Ticks | Expected y |
| --- | --- | --- | --- |
| RTX 4070 Laptop | 616.56 | 9 | 0.877375 |
| Intel RaptorLake-S Mobile | 101.7088 | 7 | 0.9237 |

Both captures matched all 42,720 checked pixels with zero color and depth
error. The edge mask excluded 480 pixels per capture. Both runs retired
all work with zero validation warnings, errors or drops. See `gpu-token.json`,
`gpu/*-comparison.json` and `gpu/{rtx,intel}/report.json`. Removed the
temporary assembled package after verifying its 45 files against the manifest.

## Next

[BL-23D-UI-01](../backlog.md#deferred-items) records native focus, pause,
step and valid and rejected F5 checks. These and BL-23B-UI-01 remain
NOT_RUN. 23e adds the resize-aware minimal HUD, script and terminal access,
font provenance and notices without bringing Editor UI into Runtime.
23f owns connected acceptance. Full REQ-23 stays NOT_RUN.
