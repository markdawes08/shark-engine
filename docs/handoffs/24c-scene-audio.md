# 24c. Scene audio

2026-12-25. Started on clean `main` at `56f68e2` after
[24b](24b-offline-audio-mixer.md). The [scene audio contract](../scene-audio.md)
and [ADR 0086](../architecture/0086-scene-audio.md) describe the offline profile.

## Delivered

AudioSource and AudioListener share Core validation, Scene queries, deferred
writes, prefab spawning, source documents, prepared scene v5, retained edits,
history, Inspector drafts and terminal commands. Older scenes retain their
encoding. FeatureWorld checks a separate copy with both components.

SceneAudio resolves prepared client sounds for a single scene revision,
checks the render origin and stages a whole mixer update. One enabled
listener controls distance gain. No listener mutes spatial sources. Multiple
listeners reject the update. Removed voices stop at the next render and
release their sounds on owner collection or close.

## Verification

Local reports are in `out/24c-work/`. The existing ignore rules cover
the builds, generated checks and local roadmap.

- Windows Debug built the changed consumers including Editor, SharkAuthor
  and SceneRunner. 25 selected CTest entries passed in `primary.xml`,
  including dependency boundaries, source, prepared content, prefab,
  authoring, Editor adapters, offline playback, Runtime guards, export and
  FeatureWorld. `more.xml` adds Core physics and the authoring protocol
  plus a rerun of scene audio with a nearly full command queue.
  `qualification.xml` checks the updated scene coverage inventory.
  All 28 distinct entries passed. The server-only Server build passed.
- Retained WSL Ubuntu `linux-asan-ubsan` passed 13 selected entries
  (`wsl-checked/tests.xml`). The initial build flagged a signed iterator
  conversion in clip validation. Using a bounded span fixed it.
  `wsl-pressure/tests.xml` reran scene audio with the queue regression.
- Both profiles checked exact stereo samples at the near, midpoint and far
  distances, rebasing, listener conflicts, missing bindings, stale updates,
  playback once, full occupancy, partial queue capacity and sound lifetime.
  The pressure case verifies an unchanged prior gain and loop, then a
  successful retry after render.

Manual UI remains paused. Native Inspector interaction is deferred under
[BL-24C-UI-01](../backlog.md#deferred-items). No endpoint playback was
attempted. Full REQ-24 remains NOT_RUN.

## Next

[24d](../roadmap/audio-plan.md) connects client Lua controls, shared play
observations and packaged clip dependencies with attribution. Preserve
the last valid scene if a replacement fails. Loose launch, package inspection
and export currently reject audio components to prevent silent loss.
Keep all file work and Scene access outside the consumer.
