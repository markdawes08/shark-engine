# M06d bone attachments and visual equipment

2026-12-12 on `main`, initially clean at `349ea74`. Follows the
[M06c rendering handoff](M06c-character-rendering.md) and
[M06 checkpoints](../roadmap/character-animation-plan.md).

## Delivered

`CharacterAppearance` resolves up to 32 socket IDs against the original
source-node identities of the exact prepared rig's joints. It evaluates
`node_to_asset * socket_local * item_local` against the displayed animation
pose, preserving affine shear and reflections. Equipment replacement validates
the complete set, tint, requested mesh leases and expected appearance revision
before publishing. An empty set detaches equipment. Evaluation returns an
owned observation or an error for the whole set.

The optional viewport appearance input adds rigid attachments through the
existing scene draw path. Body tint applies to embedded rigid and skinned
primitives. Equipment has independent tint. Draws share uploads for the same
prepared primitive and apply the actor placement and render origin once.
Prepared requests own their data through later appearance changes.
See the [appearance contract](../character-appearance.md) and
[ADR 0073](../architecture/0073-character-appearance.md).

## Verification

Built `CharacterAppearanceTests`, `CharacterAnimationTests`, `Tests` and
`SceneRenderSmoke` with `tools/windows_dev.ps1 cmake --build --preset
windows-debug` and `--parallel 2`. The six selected CTests passed in 10.70 s.
They cover appearance, playback, GUI draw, viewport, scene CLI and GPU supervisor
logic. Retained WSL Ubuntu with Clang AddressSanitizer and
UndefinedBehaviorSanitizer passed five CPU checks in 0.96 s. Both profiles
listed their selections before running. Evidence is under
`out/M06d-work/windows-tests.xml` and `out/M06d-work/wsl/tests.xml`.

CPU coverage includes reordered rig nodes, distinct mesh leases at the same
AssetId, rejected mixed-validity replacements, viewport sharing and tint,
and an attachment transform that becomes invalid at a later animation key
and recovers on return to a valid pose.

Verified the existing M06c static and skinned shader artifacts and used the
locked validation tools from `out/21e-work/validation-tools/summary.json`.
Ran `tools/scene_render_smoke.py --mode equipment` and `--mode character`
serially under `tools/windows_unelevated.py` with explicit adapter UUIDs.
The supervisor required Vulkan core and synchronization validation and NVRHI
validation. Each directory below contains the actual commands, compiler and
artifact identities, raw RGBA8/D32 files and independent comparisons.

| GPU and driver | Equipment | Character regression |
| --- | --- | --- |
| GeForce RTX 4070 Laptop, 616.56 | `out/M06d-work/equipment-rtx`, 4/4 | `out/M06d-work/character-rtx`, 4/4 |
| Intel RaptorLake-S Mobile Graphics Controller, 101.7088 | `out/M06d-work/equipment-intel`, 4/4 | `out/M06d-work/character-intel`, 4/4 |

Equipment runs checked 43,622 pixels per GPU across equip, animated replacement,
detach and retained-frame replay. Maximum color error was one byte on RTX and
zero on Intel. Maximum depth error was below `1.8e-8` on both. Retained-frame
replay was byte-identical for color and depth. Both GPUs retired all owned
frame and target resources and reported zero diagnostics. The character
regression retained its resize and two fault recovery checks. GPU fixtures
ran offscreen under the ongoing manual UI pause.

Reviewed `.gitignore`. Existing rules cover generated artifacts and evidence.

## Next

M06d passes the visual equipment checkpoint. M06e integrates replicated
semantic animation state with the existing gameplay and replica owners.
Full REQ-M06 remains NOT_RUN pending semantic replication, LOD and
connected authoring and crowd acceptance. Durable equipment and inventory
remain gameplay work for M07.
