# M06b CPU character animation

2026-12-12 on `main`, initially clean at `d44673c`. Follows the
[M06a asset handoff](M06a-character-assets.md) and the
[M06 checkpoints](../roadmap/character-animation-plan.md).

## Delivered

`CharacterAnimation` validates and owns an asset and its rest pose.
`CharacterAnimator` shares the definition and owns a displayed pose and
playback clocks. Clips use per-track endpoint clamping, STEP and LINEAR
sampling, and shortest-arc quaternion rotation. Loop clocks reduce elapsed time
before adding it to the current phase. Playback retains the rest value of each
unkeyed channel. See the [API contract](../character-animation.md) and
[ADR 0071](../architecture/0071-character-animation.md).

Crossfades advance both live clips. A fade from rest or an interrupted fade
holds its source pose and advances the destination. The animator rejects an
interior blend with incompatible signed scales and leaves its last complete
pose, clip phases and fade progress intact. Each successful update composes
the full parent-first hierarchy and joint palettes before publication.

## Verification

Both Windows Debug and retained WSL Ubuntu with Clang AddressSanitizer and
UndefinedBehaviorSanitizer passed 2/2 selected CTests. Core cases check
independent hierarchy and palette values, shortest-arc rotation, scale,
endpoints, live and interrupted transitions, and rejection of invalid poses.
The glTF suite imports and reloads the licensed strip and checks its bind
pose and half-time deformation. The [manifest](../coverage/requirements.json)
maps both suites to the character animation feature.

Built `CharacterAnimationTests` and `GltfCharacterTests` with `--parallel 2`.
Used `tools/windows_dev.ps1` with `cmake --build --preset windows-debug`
and `ctest --preset windows-debug`. WSL used the retained
`linux-asan-ubsan` build with a read-only source mount and leak detection.
Listed the selected inventory before executing both runs with
`-R '^shark\.(core\.character-animation|tools\.gltf-character)$'`
and `--output-on-failure --no-tests=error`.

JUnit evidence is under `out/M06b-work/windows-final-tests.xml` and
`out/M06b-work/wsl/tests.xml`. The initial WSL compile detected a signed array
index conversion. The revised interpolation uses the existing three-component
vector type. The diagnostic remains in `out/M06b-work/wsl-initial-build.log`.
The final suites include an exact fade endpoint regression and a large loop
advance that preserves the existing phase. Repository and contract checks
passed. Reviewed `.gitignore`. Its existing rules cover all generated evidence.

## Next

M06c connects GPU skinning to the prepared assets and checked CPU poses.
Apply `joint_to_asset * inverse_bind` in skin slot order, then place the actor
once. Rigid nodes use their full node-to-asset matrices. Keep palette upload and
lifetime limits explicit and compare bind and animated readbacks with CPU
expectations. Full REQ-M06 remains NOT_RUN pending the remaining checkpoints.
This checkpoint's evidence is CPU-only and manual UI testing stays paused.
