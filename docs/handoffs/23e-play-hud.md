# 23e. Play HUD

2026-12-25. Started on clean `main` at `d9aefd2` after
[23d](23d-packaged-runtime-play.md). Fifth of the [input and HUD checkpoints](../roadmap/input-hud-plan.md).

## Delivered

[Lua, C++ and terminal examples](../play-hud.md) cover the new
`shark.hud.show`, `RuntimePlay::hud` and `scene.physics` display values.
The offline simulation publishes only completed updates. Original play
receipts retain their HUD. Host pause and script flags compose without
changing authority, inputs, scene revision or history.

Editor play and Runtime share one final unlit draw for score, PAUSED,
GAME OVER and the R restart hint. [ADR 0083](../architecture/0083-play-hud.md)
describes resize, depth, budgets and reuse. Views below 64 pixels on either
axis hide the overlay. The prompt assumes the default R binding. No action
is handled automatically by a label. The original [Shark Five](../../assets/fonts/SharkFive/provenance.json)
bitmap source is embedded in EngineClient. Runtime packages include its
MIT notice and pinned provenance. Existing ignore rules cover generated
output. The glyph source uses LF for stable identity.

## Verification

Evidence is under `out/23e-work/`. Used `tools/windows_dev.ps1` with
`cmake --build --preset windows-debug` for the affected Core, Tools,
play, Client, Editor, Runtime and test targets. Built Release with
`cmake --build --preset runtime-only --target Runtime`. Selected CTests
from the inventory with `-R`, `--no-tests=error`, `--output-on-failure`
and `--output-junit`. Coverage adds `lua.hud.show` to the existing
FeatureWorld play lifecycle and maps `client.play-hud` separately.

| Profile | Results | Evidence |
| --- | --- | --- |
| Windows Debug | 7/7 in 13.87 s. Lua, script runtime, server play isolation, FeatureWorld, protocol and editing pipes | `owners.xml` |
| Windows Debug | 11/11 in 12.80 s. Editor play and GUI adapters, GUI equality, frame loop, offscreen and viewport, package and scene launch, Python smoke controls and boundary | `client.xml` |
| Windows Debug | 2/2 in 29.13 s. Coverage and FeatureWorld processes | `qualification.xml` |
| Windows final checks | 3/3 in 14.86 s. Headless Editor pause and resume draws, viewport and updated coverage | `final.xml` |
| Windows Python | 36/36 in 26.57 s via `python -B tools/tests/test_runtime_package.py`, including stale font source and altered or missing notices | Package unit tests |
| WSL Ubuntu Clang ASan and UBSan, leak detection on | 8/8 in 7.35 s. Lua runtime, Editor physics, GUI equality, viewport, package and launch, FeatureWorld and terminal edits | `wsl/tests.xml` |

The existing five-tick recording produced matching scores and display flags
in the Editor adapter and Runtime. Focused cases covered strict Lua types,
client phases, authority, failed ticks and a signed minimum score with all
labels at extents from 64 by 64 to 2048 by 2048.

## Release export and readback

The plain shell lacked Ninja. The first export rejected at freshness checks
before publication (`assembly.log`, `export-without-dev-env.json`). Running
the same fixture through the Windows developer wrapper passed. The temporary
FeatureWorld copy contained a static cube, ground, camera and client script.
`tools/package_runtime.py export` produced manifest SHA-256
`3fb4664390361f19b2e4114827ca9f586166aacf112cd7e94147ca76ab82925f`.
After source removal the standard-user deployment check relocated the package
outside the checkout through a path with spaces and Unicode. Inspection, exact
font inventory, module checks and launches on both GPUs passed with validation
off. See `export.json`, `manifest.json`, `deployment-token.json` and
`isolated/summary.json`. The protected Runtime target excludes ImGui and Tools.

Separate serial runs used the same package, each explicit adapter UUID,
`--validation required --frames 8`, captures and requested extents 160 by
120 and 640 by 480. Reused the unchanged scene-unlit generation
`c1cf5e21d7eadadee2579940e049d961b11055aaa9062f49a81dcd03d31b8ffc`
and validation tools from `out/21e-work/` under dependency lock
`cdf9039260dd4fd9d06c39039d84163f67bfa1bdf8fc226a1e21d495f322d8ef`.
DXC archive SHA-256 was `ad31b1fc8443175d204f77a611fdb3ef2ec42759bdc2f1167368de24a4a7e7f1`.

Lua changed the initial score of -10 to 120 with all labels enabled.
Scene revision stayed at 3. An independent CPU reference used the pinned
glyph rows, expected placements, sRGB transfer and cube depth under the
centered text. Checked every pixel at 240 by 180 and 960 by 720 on each GPU.

| GPU | Driver | Maximum color error in bytes | Maximum depth error |
| --- | --- | --- | --- |
| RTX 4070 Laptop | 616.56 | 0 | 0 |
| Intel RaptorLake-S Mobile | 101.7088 | 1 | 0 |

All four captures passed the existing one-byte and 0.00001 tolerances.
Zero warnings, errors or dropped diagnostics. All work retired. See
`gpu-token.json`, `gpu/environment.json`, `gpu/*-comparison.json` and
the individual `report.json` files. Removed the 47-file temporary export
after verifying all hashes.

## Next

23f owns connected play acceptance including live resizing, repeated play,
focus and an isolated HUD. The size checks above used separate launches.
No manual desktop interaction was performed. See [BL-23B-UI-01,
BL-23D-UI-01 and BL-23E-UI-01](../backlog.md#deferred-items).
Full REQ-23 remains NOT_RUN.
