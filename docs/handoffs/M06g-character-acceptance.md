# M06g character authoring and crowd acceptance

2026-12-24 on Windows, from main `cbed8f5`. Implementation, automated
authoring and both local crowd profiles passed. Full REQ-M06 stays
**NOT_RUN** for the [deferred Editor interaction](../backlog.md#deferred-items)
under BL-M06G-UI-01.

## What changed

The [shared character profile](../character-authoring.md) lives in the
existing glTF character sidecar. Use one metadata draft and exact write
token, refresh the catalog and explicitly import for Client. The worker
resolves clip and joint references before publication. A fresh preparation
checks source closure, cache key, payload and rig again. Static glTF and
existing profiles without presentation keep their previous behavior.

Editor Assets exposes the fields and the viewport can show the selected
character over the current scene. Both front ends use the same saved
sample, appearance and LOD rules. `asset.importers` describes the fields,
`character.prepare` reports the resolved sample and `scene.capture` accepts
`character_id` when configured with the skinned shader. Added
`tools.character-presentation` and `terminal.character.prepare` coverage.
A preview has one sampled pose, optional generated triangle fans and up
to eight cube or plane attachments. It creates no Scene entity, gameplay
authority, animation clock or packaged runtime asset.

[ADR 0076](../architecture/0076-character-authoring-and-crowds.md) covers
the synchronous offscreen changes. Each target can retain one compatible
set of idle resources following proven completion and readback. Each frame
rewrites current inputs and copies both outputs. A layout miss, resize,
drain or close retires the idle set. Track it separately from transient
work and preserve active ownership on uncertain completion.

## Local crowd results

Ran the [predeclared workload](../roadmap/character-animation-plan.md#crowd-acceptance-profile)
serially with required Vulkan core, synchronization and NVRHI validation.
All 32 actors stayed visible with their attachments. Each submission drew
65 objects and uploaded 32 palettes. Both runs completed 60 warm-up and
300 measured frames, rejected a 33rd required actor and completed a fresh
recovery frame. No validation warnings or errors.

| End-to-end wall time in ms | p50 | p95 | p99 | Worst (frame) | Run seconds |
| --- | ---: | ---: | ---: | ---: | ---: |
| RTX 4070 Laptop 616.56, 1920 x 1080 standard | 17.8823 | 28.8359 | 30.9966 | 33.3871 (161) | 22.580 |
| Intel RaptorLake-S Mobile 101.7088, 1280 x 720 reduced | 17.2378 | 20.2342 | 21.4579 | 23.9058 (186) | 16.761 |

Nearest-rank percentiles include observation through completed RGBA8 and
D32 readback. File writes and independent comparisons follow timing.
No samples were removed. The RTX limits were 33.33 ms p95 and 50 ms p99.
Intel has a correctness and resource gate only. Separate CPU wall intervals
are in each summary. These measurements apply to this two-joint rig on
this PC. They establish no production capacity or general client FPS.

| Measured work | RTX | Intel |
| --- | ---: | ---: |
| Evaluated / held poses | 6,583 / 3,017 | 4,648 / 4,952 |
| Reduced draws / resident mesh changes | 5,218 / 34 | 5,832 / 42 |
| Maximum projected mesh error in pixels | 0.00000319 | 0.00000477 |
| Variant load / ready handoff in ms | 0.7780 / 0.0063 | 2.7423 / 0.0097 |
| Client / supervisor peak working set in bytes | 155,025,408 / 54,800,384 | 103,624,704 / 49,295,360 |
| Combined peak upper bound in bytes | 209,825,792 | 152,920,064 |
| Renderer device resource peak in bytes | 34,298,400 | 15,448,960 |
| Evidence upper bound in bytes | 50,403,479 | 22,754,805 |
| Available Windows / WSL bytes before launch | 10,788,286,464 / 15,578,824,704 | 10,892,083,200 / 15,627,370,496 |
| Free disk bytes before launch | 154,677,342,208 | 154,380,132,352 |

WSL remained resident. No parallel Shark builds or client workloads ran
during measurement. The renderer estimate counts texture and buffer memory
requirements including readback and staging. It excludes opaque driver,
pipeline and command storage. Process peaks cover host allocations. The
fixture used 7,123 bytes, the encoded variant 1,794 bytes and the decoded
rig budget including staged replacement 10,539 bytes. Frame peaks on both
devices were 11,744 upload bytes, 28,160 pose bytes and 1,734 submitted
indices. Mesh depth error stayed below 3.22e-16 and held poses below 100 ms.

Seed 1337 drives 16 player and 16 NPC presentations with two focused
actors. The fixture feeds the local predictor and timed replica cache
at 20 Hz with a fixed 1/60 s display step. It uses the licensed strip,
two generated translation tracks, a six/two triangle mesh pair, one cube
per actor and a static plane. It withdraws the lower mesh on frames
105 through 134, polls one checked asynchronous reload without blocking,
swaps idle and locomotion at 150, corrects local position by 0.2 m at
180 and shifts the origin by 1,024 m at 210. The focused body and socket
are checked each frame. Independent probes on frames 0, 120 and 240
passed 582/582 color and depth comparisons per GPU. Maximum color error
was zero and depth error was below 6.76e-8. Live network and server
processes are outside this timing interval. Reuse the [M06e motion
checks](M06e-character-motion.md) at `8fa6b91` for unchanged network semantics.

## Reproduction and evidence

Local receipts are under `out/M06g-work/`. Build `SceneRenderSmoke`
with the Windows Release preset. Run the following once per adapter
with a fresh output path. Use `crowd` with
`863d6f59a51894ab8b4829aa9460c78d` or `crowd-reduced` with
`868088a7040000000002000000000000`.

```powershell
$py = (Resolve-Path .tools/venv/Scripts/python.exe).Path
& $py tools/windows_unelevated.py --timeout 160 --evidence "$dir-token.json" -- $py tools/scene_render_smoke.py --executable build/windows-release/bin/SceneRenderSmoke.exe --mode $mode --device $uuid --shaders out/M06c-work/scene-shaders --skin-shaders out/M06c-work/character-shaders --validation required --validation-manifest out/21e-work/validation-tools/summary.json --build-dir build/windows-release --output $dir
```

`rtx-recycle` and `intel-recycle` contain the qualifying summaries, raw
frame observations, environment and readbacks. Both used MSVC 19.51.36248.0,
executable SHA256 `742280347b0b1742a65430664a6bf273f563ff3402f7fb8e4ddd6f91f0b5d115`
and source fingerprint `ac890950700024b1962f80416837aa3fa29f1d41f8bf618e3e89f2d3861599d7`.
The summaries bind the artifacts and fixture inputs. Earlier RTX runs
missed the frame target. Baseline `crowd` measured 315.81 ms p95,
`rtx-reuse` 62.24 ms and `rtx-batched` 39.34 ms. Reusing completed
resources, batching transitions and finally recycling readback storage
brought the same workload inside both targets. The failures remain recorded.

## Focused verification

Used `tools/windows_dev.ps1` with the Windows presets, CTest inventory,
filtered runs with `--no-tests=error --output-on-failure` and JUnit output.
Built Editor, SharkAuthor, SharkAuthorClient and affected test targets.
The retained Ubuntu Clang 18 ASan and UBSan checks included leak detection.

| Selection | Result and receipt |
| --- | --- |
| Windows Debug boundary, editor assets and GUI, animation, appearance, glTF, viewport, graphics resources and public authoring processes | 13/15 initially in `debug.xml` (25.31 s). Corrected fixture token lifetime and protocol scope expectations. Both passed in `debug-recheck.xml` (4.21 s). |
| Windows Debug after offscreen changes | 7/7 in `debug-render.xml` (5.88 s), covering graphics, presentation, GPU resources, offscreen, scene viewport, GUI draw and Editor adapter |
| Windows Release scene smoke supervisor and CLI | 2/2 in `release-cli.xml` (16.23 s) |
| WSL CPU import, authoring, animation, appearance, editor assets and viewport | 13/13 in `wsl/tests.xml` (9.13 s) |
| WSL CPU graphics after offscreen changes | 6/6 in `wsl-render/tests.xml` (2.00 s) |
| Release native static render, character, equipment and fault modes | All four passed on each GPU, including resize, recovery and teardown. See the corresponding `-rtx` and `-intel` summaries. |

`terminal-final-rtx` and `terminal-intel` used Debug SharkAuthorClient
over stdio on isolated project copies. Wrote the [example profile](../character-authoring.md#example),
imported it, took the terminal job and reopened in a fresh process.
Both resolved the same key, Turn at 0.2 seconds and Tip at node 0.
The 160 x 120 static and posed captures passed independent color and
depth checks on 18,764 and 18,291 pixels per GPU respectively. Scene
revision was unchanged by capture. The test discarded its camera edits.

The contract self-test, repository checks, clang-format on the 37
changed C++ files and `git diff --check` passed. Git will normalize
`engine_tools/CMakeLists.txt` from CRLF to LF on staging. The measured
fingerprint above covers its working copy bytes before normalization.

No manual Editor interaction was attempted. Keep BL-M06G-UI-01 open until
the user resumes it. Generated evidence stays ignored. Assignment 22 is
next in manifest order. Start with authored and runtime Scene isolation,
explicit teardown and shared offline play controls. Discard play edits
by default and keep connected Server time independent.
