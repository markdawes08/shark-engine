# M06 animated characters and dense-world presentation

Follow the [MMORPG plan](mmorpg-plan.md), [ADR 0006](../architecture/0006-v1-profile.md),
[human and agent plan](human-agent-plan.md) and [testing policy](../testing-policy.md).
These checkpoints share one REQ-M06 gate. M05's deferred native UI work remains
in the [backlog](../backlog.md). Manual UI testing remains paused.

| Step | Deliverable and evidence |
| --- | --- |
| M06a | [Character assets](../character-assets.md). Import a licensed rig through the shared glTF pipeline. Check joint and clip limits, skin bindings, split vertices, invalid input, cache replacement and Core reload. See the [handoff](../handoffs/M06a-character-assets.md). |
| M06b | CPU rest poses and joint palettes, STEP and LINEAR sampling, clamp and loop modes, and checked crossfades. See [Character animation](../character-animation.md) and the [handoff](../handoffs/M06b-character-animation.md). |
| M06c | GPU skinning, shared static and animated viewport draws, bounded palette uploads, and bind and animated readbacks. See [GPU character rendering](../character-rendering.md) and the [handoff](../handoffs/M06c-character-rendering.md). |
| M06d | Bone sockets, revisioned equipment replacement, and body and item tint. See [Character appearance](../character-appearance.md) and the [handoff](../handoffs/M06d-character-appearance.md). |
| M06e | [Replicated character motion](../character-motion.md) drives idle and locomotion from authoritative movement. Cover corrections, life changes, origin shifts and streaming. Client root motion and clip events grant no displacement, damage or rewards. See the [handoff](../handoffs/M06e-character-motion.md). |
| M06f | Actor, mesh and animation LOD. Define visibility, error thresholds, upload, memory, streaming and frame budgets before acceptance. Preserve gameplay-relevant visibility and test transitions at distance and under pressure. |
| M06g | Connect shared Editor and terminal character, clip, attachment and LOD authoring to saved assets, preparation, reload and rendering. Measure LOCAL-MMO-1 with 32 visible animated actors on the RTX 4070 Laptop and check the reduced-quality Intel profile. Cover corrections, streaming, attachments and static regressions. |

Verify each changed path as it lands and reuse applicable evidence. Record actual
measurements and unperformed gates separately. The crowd fixture establishes no
production capacity or Intel frame rate guarantee. Assignment 22 follows M06.
