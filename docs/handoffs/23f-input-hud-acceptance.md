# 23f. Input and HUD acceptance

2026-12-25. Started on clean `main` at `e08e6eb` after [23e](23e-play-hud.md).
The automated [input and HUD checkpoints](../roadmap/input-hud-plan.md) pass.
Full REQ-23 stays NOT_RUN pending manual interaction.

## Recorded play

[Recorded gameplay](../../tests/runtime_play_parity_tests.cpp) feeds the same
nine device snapshots through separate Editor and packaged Runtime bindings.
Each host plays twice with fresh sessions. A third pass sends the matching
named changes through the retained `scene.physics` protocol. The expected
scores are fixed independently of the bindings.

| Input | Score |
| --- | --- |
| Space press, held, repeat | 11, 12, 15 |
| Space release and primary tap, then idle | 118, 118 |
| R tap, then Space press | 0, 11 |
| Lose focus, regain focus | 14, 14 |

The first trigger contact enables primary scoring. The R action resets the
script score. The body continues to fall. Check poses, callback logs,
pause and end flags, one release on cancellation, exact start/step/stop
replies, fresh state and unchanged authoring. The nine ticks use the
in-process terminal adapter. The existing process test exercises actual
pipes separately. The [headless GUI test](../../tests/editor_gizmo_gui_tests.cpp)
now loses focus with W held, resumes with one release and requires a fresh
viewport click before gameplay can receive another press.

## Scripted GPU fixture

Use a temporary copy of FeatureWorld with the startup camera at (0, 0, 3),
orthographic height 3, near 1 and far 9. Keep the white unit cube at the
origin with a static body. Add a static floor at (0, -1, 0) with half extents
(4, 0.5, 4). Give the cube an enabled [client script](../standalone-export.md#client-scripts)
and export with the scene-unlit shader pair. The display values are set by Lua.

```lua
local next_tick = 0
function on_init() shark.hud.show(-10, false, false, false) end
function on_fixed_update()
    assert(shark.time.tick() == next_tick)
    assert(type(shark.input.action('jump').pressed) == 'boolean')
    next_tick = next_tick + 1
    shark.hud.show(120, true, true, true)
end
function on_destroy() assert(next_tick >= 0) end
```

Run the existing lifecycle executable in the standard-user validation
environment, once per adapter, serially.

```powershell
build/windows-debug/bin/RuntimeSceneLifecycle.exe --package "$package/bin/startup.sharkstart" --device $uuid --validation required
```

The [package path](../../tests/runtime_scene_lifecycle.cpp) steps once
and keeps the simulation and graphics device alive through 240 by 180,
960 by 720 and restoration. Each size presents the same scene twice, first
plain and then with all four labels. Require changed color, identical depth,
visible geometry, unchanged simulation and byte-exact restoration. Compare
each phase's SHA-256 values to the same-device Runtime capture using raw
RGBA8 and depth converted from little-endian f64 to f32. Compare the
isolated deployment's small capture directly with the small reference.

The [23e references](23e-play-hud.md) used the same Runtime, scripts, scene,
shader bytes and drivers. Only toolchain and shader provenance files differed
in the final export. Rechecked every reference pixel against the pinned glyph
rows, sRGB colors, label positions and cube depth. The score and restart glyph
scales were 2 and 5 pixels. Center text scales were 3 and 10. The cube covers
3,600 and 57,600 pixels at depth 0.1875. Background depth is 1.

| Device | Driver | Maximum color error in bytes | Maximum depth error | Live vs reference |
| --- | --- | --- | --- | --- |
| RTX 4070 Laptop | 616.56 | 0 | 0 | Exact |
| Intel RaptorLake-S Mobile | 101.7088 | 1 | 0 | Exact |

Both met the existing one-byte and 0.00001 tolerances. Both retired three
generations and all six presentations with no warnings, errors or dropped
diagnostics. The separate protected Release package ran outside the checkout
after the temporary source was removed. CPU inspection, module checks,
Shark Five license and provenance, and both two-frame launches with validation
off passed. The dependency boundary excludes ImGui and Tools.

## Verification and evidence

Local logs are in `out/23f-work/`. No shipping API, shader, asset or
dependency changed. The existing ignore rules cover generated files.

- Windows Debug passed 21 distinct selected CTests using `tools/windows_dev.ps1`,
  `cmake --build --preset windows-debug` and `ctest --preset windows-debug -R`
  with JUnit output. See `debug.xml`, `parity.xml`, `packaging.xml` and
  `dpi-smoke.xml`. Coverage includes input, frame, Lua, play, Editor GUI,
  terminal pipes, FeatureWorld, scene, package, export and boundary checks.
- WSL Ubuntu passed 13 distinct CPU checks with ASan, UBSan and leak detection.
  See `wsl/tests.xml`, `wsl-final/tests.xml` and `wsl-prepare/tests.xml`.
- Built `Runtime` with the `runtime-only` preset. Final `tools/package_runtime.py export`
  manifest SHA-256 was `b29692bd998c66395a5c4abe63c2e67c9c2cace1be16bff176f798b31a70c6ec`.
  See `current/export.json`, `current/manifest.json`, `current/isolated/summary.json`
  and `current/deployment-token.json`.
- Native evidence is in `current/gpu-final/`, including layer settings, raw
  process logs, per-device phase reports and image comparisons. See also
  `current/gpu-final-token.json` and `current/scene-token.json`. Used the
  locked validation tools from 21e with the M06c scene shader generation
  `5b058f884afa263a8bb0629403b6cd7ba104235f3b9239c33780a9c8886ac433`.
- [Runtime scene smoke](../../tools/runtime_scene_smoke.py) now checks the
  original logical sizes against independently supplied display DPI. Both
  GPUs passed FeatureWorld, fresh and imported readbacks and all seven
  lifecycle phases with `--dpi 144`. Actual extents were 240 by 180 and
  300 by 216. See `current/scene-rtx/summary.json` and
  `current/scene-intel/summary.json`. The default 96 DPI and offscreen
  reference dimensions remain unchanged.

## Issues resolved during qualification

The first parity run sent one input as an object. Using an explicit event
list fixed the fixture. The Windows build needed a qualified Client namespace
for native fault injection. WSL scene preparation needed the example project
lock, so the rerun mounted a private writable copy of FeatureWorld over the
read-only source in the isolated build namespace.

The first local HUD comparison helper omitted the reference computation.
The scene supervisor then rejected an older pipeline record from 21e.
The current generation has identical shader binaries. Re-exported, relocated
and checked both GPUs with current provenance. The original scene fixture
timed out on the scaled desktop. A forced 160 by 120 resize produced 176 by
120 due to the window minimum. The corrected fixture uses the window scale
for the logical sizes, and the supervisor checks against the specified DPI.
Earlier logs including `gpu.log`, `legacy.log` and `legacy-dimensions.log`
remain available. No display settings or acceptance tolerances changed.

## Remaining work

[BL-23B-UI-01, BL-23D-UI-01 and BL-23E-UI-01](../backlog.md#deferred-items)
retain native focus, controls, reload and readability checks. Manual UI
testing stays paused. Assignment 24 is next for audio components and script
control. M07 owns the broader RPG interface.
