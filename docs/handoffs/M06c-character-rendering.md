# M06c GPU character rendering

2026-12-12 on `main`, initially clean at `b5a3d91`. Follows the
[M06b playback handoff](M06b-character-animation.md) and the
[M06 checkpoints](../roadmap/character-animation-plan.md).

## Delivered

The character viewport overload reads the displayed pose from a live
`CharacterAnimator`. It produces an owned request with shared geometry,
bounded palettes per actor and skin, four influence lanes and full transforms
for rigid nodes. The skinned vertex stage deforms in asset space and applies
origin-relative actor placement once. Skinned draws are two-sided to account
for triangle orientation changes under blending. The scene's current unlit
color and depth profile covers both static and animated draws.

Native buffers and bindings follow the existing scene frame and completion
lifetimes. GUI resource equality includes palette, influence and shader
values. The public request is checked again before device calls. See the
[rendering contract](../character-rendering.md) and
[ADR 0072](../architecture/0072-character-rendering.md).

## Verification

Built `SceneRenderSmoke`, `Tests`, `GltfCharacterTests` and
`CharacterAnimationTests` through `tools/windows_dev.ps1 cmake --build
--preset windows-debug` with `--parallel 2`. Listed the CTest inventory and
ran the selected GUI, shader interface, viewport, CLI, Core playback, glTF
character and tooling suites. Windows Debug passed 8/8, with the four affected
Client suites passing again after the Clang portability fix.
The retained WSL Ubuntu Clang AddressSanitizer and UndefinedBehaviorSanitizer
build passed 4/4 for GUI draw, shader interface, viewport and Core playback.
Find JUnit records under `out/M06c-work/windows-tests.xml`,
`windows-final-tests.xml` and `wsl/tests.xml`. The initial WSL failure
for missing explicit aggregate defaults is in `wsl-initial-build.log`.

Built and verified both shader recipes with pinned DXC 1.9.2609.5 and
spirv-val through `tools/shader_pipeline.py`. The character shader digest is
`e6d8e6d813e3e36b8d0a623d50147eb6b2c335376e92032e64f1509b8b9d8147`.
The static shader build reproduced its previous bytes. Manifests are under
`out/M06c-work/character-shaders` and `scene-shaders`.

Ran `tools/scene_render_smoke.py --mode character` and `--mode render`
serially with explicit UUIDs, the Windows standard-user launcher, required
Vulkan core and synchronization validation, and NVRHI validation. The final
run summaries, exact child command lines, compiler and artifact identities,
and raw RGBA8/D32 readbacks are under `out/M06c-work/` in these directories.

| GPU and driver | Character evidence | Static regression |
| --- | --- | --- |
| GeForce RTX 4070 Laptop, 616.56 | `character-rtx-verified`, 4/4 | `static-rtx-verified`, 5/5 |
| Intel RaptorLake-S Mobile Graphics Controller, 101.7088 | `character-intel-verified`, 4/4 | `static-intel-verified`, 5/5 |

The character oracle checked 35,803 pixels per GPU across bind, animated,
resized and static frames. Each mixed frame draws two poses of the same
reloaded rig with rigid props and a static occluder. Maximum character color
error was zero bytes and maximum D32 error was below `2e-8`, within the
existing one-byte and `1e-5` tolerances. Both GPUs recovered from partial
palette allocation and a completion timeout, with new draws blocked until
drain. Frame resources retired after completion and target generations
retired on resize and close. All final runs reported zero diagnostics.
The first RTX attempt under `character-rtx` remains a failed evidence run.
The child rendered successfully but its input digest did not match after
a concurrent edit. The rebuilt and verified runs use the final inputs.

Reviewed `.gitignore`. Generated shaders, build output and evidence use
existing ignored locations. The focused verification uses offscreen GPU
fixtures and device-free tests under the manual UI pause.

## Next

M06c passes the current-machine GPU skinning checkpoint. M06d adds
bone attachments, visual equipment and customization using the checked
node matrices. Full REQ-M06 remains NOT_RUN pending attachments,
replicated state, LOD, connected authoring and crowd acceptance.
