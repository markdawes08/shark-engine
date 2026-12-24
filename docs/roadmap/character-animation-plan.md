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
| M06f | [Character LOD](../character-lod.md) covers visibility, mesh and animation transitions, error limits and resource pressure. See the [handoff](../handoffs/M06f-character-lod.md) and the crowd profile below. |
| M06g | [Shared character authoring](../character-authoring.md) connects saved clips, attachments and detail settings to reload and rendering. The [handoff](../handoffs/M06g-character-acceptance.md) covers both crowd profiles, corrections, streaming and static regressions. |

Verify each changed path as it lands and reuse applicable evidence. Record actual
measurements and unperformed gates separately. The crowd fixture establishes no
production capacity or Intel frame rate guarantee. Assignment 22 follows M06.

## Crowd acceptance profile

These are M06g targets set before measurement under
[LOCAL-MMO-1](../architecture/0007-mmorpg-architecture.md). Both measured
profiles passed. Full REQ-M06 stays NOT_RUN pending the native Editor
checks under [BL-M06G-UI-01](../backlog.md#deferred-items).
Use the existing unlit scene pipeline with linear RGBA8 and D32, one view,
one submission in flight and no dynamic resolution.

| Device | Resolution and policy | Frame target |
| --- | --- | --- |
| RTX 4070 Laptop | 1920 × 1080, standard | p95 at most 33.33 ms and p99 at most 50 ms |
| Intel integrated | 1280 × 720, reduced | Report p50, p95, p99 and maximum. Qualify correct output and bounded work without an FPS gate. |

Use a Release build and a monotonic wall clock from motion observation
through completed offscreen readback, excluding file writes. Include
selection, pose, packing, device work and completion waits. Separate these
end-to-end samples from CPU timings and any GPU timestamps. Keep validated
correctness captures and independent numerical comparisons on both devices.
The RTX target is for this synchronous fixture. Assignment 34 owns wider
client performance qualification.

* Run 60 warm-up and 300 measured frames with seeded, fixed 1/60 s display
  steps and 20 Hz motion. Use 16 player and 16 NPC presentations, one focused
  player and one focused target, 30 gameplay actors and no decorative stand-ins.
  Keep all 32 visible. Use the licensed two-joint strip with a matching
  three-triangle fan per original triangle, six full and two reduced body
  triangles per actor, one rigid socket-mounted cube per actor and a static
  plane. Share the two mesh levels. Split actors evenly between idle and
  locomotion, swap at midpoint and include near, middle and far views.
  Record thresholds crossed, actual draws, uploads, sampled and held poses,
  per-actor visibility and error maxima. This deliberately small fixture
  measures this content only.
* During measurement withdraw the optional mesh for 30 frames, restore
  it through checked preparation, apply a movement correction and shift
  the render origin by 1024 m with matching camera and actor coordinates.
  Keep the source and equipped items resident. Allow one pending variant,
  up to 2 MiB encoded, and at most one ready replacement per frame. Require
  zero blocking reads or job waits in preparation, a maximum 2 ms owner
  handoff for an already prepared variant, no lost actors or attachments,
  and the [mesh and pose error limits](../character-lod.md#distance-and-error)
  throughout. Record load latency and worst frame separately.
* Use the default 8 MiB upload, 8 MiB retained pose, 1,572,864 submitted
  index and 32 visible actor limits. Cap resident rig and variant data,
  including staged replacement, at 64 MiB decoded. Record peak process
  working set and device allocations. Allow 2 GiB for the client and 512 MiB
  of renderer-owned device resources, including staging and readback.
  After measurement offer one additional required visible actor and verify
  rejection and clean recovery. End the run within 120 seconds per device.
* Run one client under one supervisor at a time. Cap supervisor memory at
  512 MiB and combined working set at 2.5 GiB. Record concurrent workloads,
  free Windows and WSL memory, free disk and actual peaks. Keep fixture
  files within 32 MiB and retained evidence within 256 MiB per device.
  The supervisor owns scratch cleanup and retains timing summaries, selected
  readbacks and unexpected failures. Run network/process integration
  separately from frame measurement.
