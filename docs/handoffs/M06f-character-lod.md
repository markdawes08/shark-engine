# M06f character level of detail

2026-12-24 on `main`, initially clean at `8fa6b91`. Follows
[M06e motion](M06e-character-motion.md). See [ADR 0075](../architecture/0075-character-lod.md)
and the [runtime contract](../character-lod.md).

## Delivered

The new EngineClient view selects visible actors, a compatible mesh and
an animation cadence. Motion observations can now supply absolute playback
without first evaluating the skeleton. The view updates placement every
frame and uses the same displayed skeleton for body and equipment. A
failed frame leaves previous pose history intact. Visible gameplay actors
are required. Decorative actors can leave under pressure.

The lower mesh uses validated triangle fans. Posed geometric error, depth
and silhouette checks can override a distance decision. Missing variants
use the resident source. The existing packer counts actual shared uploads,
including rigid draws and every palette, and retires an incomplete optional
actor before publishing. No shader, wire, saved format or native lifetime
change was needed.

## Verification

Used `tools/windows_dev.ps1 cmake --build --preset windows-debug` with
`--parallel 2` for Tests, CharacterAnimationTests, CharacterAppearanceTests,
SceneRenderSmoke and SeamlessWorldTests. The first PowerShell wrapper treated
CMake's new-source glob notice as an error. The build completed and a normal
incremental invocation confirmed success. See `windows-build-confirm.log`.
Listed CTests and ran selections with `--no-tests=error --output-on-failure`.
Evidence is under the ignored `out/M06f-work/` directory.

| Profile | Result | Report |
| --- | --- | --- |
| Windows Debug | 10/10 in 28.40 s | `windows-tests.xml` |
| Windows Debug after tightening optional actor admission | 4/4 in 3.58 s | `windows-packing.xml` |
| Retained WSL Ubuntu Clang ASan and UBSan, leak detection on | 6/6 in 9.70 s | `wsl/tests.xml` |

Windows covered scene rendering, animation, appearance, seamless world,
scene smoke supervision, header boundaries and the four Client checks
repeated after the packing change (viewport, GUI draw, GPU resources and
scene render CLI). WSL covered viewport, GUI draw, GPU resources, animation,
appearance and seamless world. Its exact selection is in `wsl-checks.sh`.

The CPU viewport fixture admitted 32 actors with one shared three-index
mesh, 96 submitted indices and 4,776 upload bytes. It rejected a one-unit
shortfall in each of three budgets. A separate 129-palette candidate
rejected when required and kept exactly 65 complete draws and palettes
when the last 64-palette actor was decorative. The equipment case retained
an actor with only the attached item in view.

Ran `tools/scene_render_smoke.py` through `tools/windows_unelevated.py`
serially with required Vulkan core, synchronization and NVRHI validation,
the locked `out/21e-work/validation-tools/summary.json` and verified
`out/M06c-work/` scene and character shader generations. Each directory
contains exact device, executable, artifact and command identities, raw
RGBA8/D32 and independent comparisons.

| Adapter and driver | Equipment including LOD | Character regression |
| --- | --- | --- |
| GeForce RTX 4070 Laptop 616.56 | `equipment-rtx` 5/5 | `character-rtx` 4/4 |
| Intel RaptorLake-S Mobile 101.7088 | `equipment-intel` 5/5 | `character-intel` 4/4 |

The LOD packet shared two reduced body triangles per actor in place of
six. The oracle checked 10,775 pixels per GPU for this packet. Both color
and depth matched the corresponding replacement packet byte for byte on
each device. Across all cases the maximum color error was one byte on RTX
and zero on Intel. Maximum depth error was below `1.83e-8`. Both devices
passed retained replay, resize, allocation and timeout recovery, teardown
and zero-diagnostic checks.

Reviewed `.gitignore`. Existing rules cover generated evidence and builds.
Manual UI remains paused.

## Next

M06f passes. The CPU admission test and small GPU readbacks do not establish
crowd performance. M06g owns shared Editor and terminal authoring, saved
preparation and reload, and the [crowd acceptance profile](../roadmap/character-animation-plan.md#crowd-acceptance-profile).
Full REQ-M06 remains NOT_RUN.
