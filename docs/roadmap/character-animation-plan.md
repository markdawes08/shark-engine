# M06 animated characters and dense-world presentation

Follow the [MMORPG plan](mmorpg-plan.md), [ADR 0006](../architecture/0006-v1-profile.md),
[human and agent plan](human-agent-plan.md) and [testing policy](../testing-policy.md).
These checkpoints share one REQ-M06 gate. M05's deferred native UI work remains
in the [backlog](../backlog.md). Manual UI testing remains paused.

| Step | Deliverable and evidence |
| --- | --- |
| M06a | [Character assets](../character-assets.md). Import a licensed rig through the shared glTF pipeline. Check joint and clip limits, skin bindings, split vertices, invalid input, cache replacement and Core reload. See the [handoff](../handoffs/M06a-character-assets.md). |
| M06b | CPU poses and playback. Check rest pose and joint matrices, STEP, LINEAR with shortest-arc quaternion rotation, endpoint clamping, looping, transitions and blending. Cover absent channels, signed scales and invalid poses. |
| M06c | GPU skinning and animated rendering. Connect prepared assets, validate bind and animated output against CPU expectations, bound palette uploads and preserve static rendering and resource lifetimes. |
| M06d | Bone attachments, visual equipment and customization. Validate socket references, transforms and replacement while a pose changes. Inventory and durable ownership stay with gameplay. |
| M06e | Replicate semantic animation state through existing gameplay and replica owners. Cover authoritative motion, corrections, life changes, origin shifts and streaming. Client root motion and clip events grant no displacement, damage or rewards. |
| M06f | Actor, mesh and animation LOD. Define visibility, error thresholds, upload, memory, streaming and frame budgets before acceptance. Preserve gameplay-relevant visibility and test transitions at distance and under pressure. |
| M06g | Connect shared Editor and terminal character, clip, attachment and LOD authoring to saved assets, preparation, reload and rendering. Measure LOCAL-MMO-1 with 32 visible animated actors on the RTX 4070 Laptop and check the reduced-quality Intel profile. Cover corrections, streaming, attachments and static regressions. |

Verify each changed path as it lands and reuse applicable evidence. Record actual
measurements and unperformed gates separately. The crowd fixture establishes no
production capacity or Intel frame rate guarantee. Assignment 22 follows M06.
