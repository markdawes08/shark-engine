# M06e replicated character motion

2026-12-24 on `main`, initially clean at `3835aac`. Follows the
[M06d appearance handoff](M06d-character-appearance.md) and
[M06 checkpoints](../roadmap/character-animation-plan.md).

## Delivered

RegionWorld and RegionGateway publish idle or locomotion with the completed
simulation tick and authorized pose. A life change replaces the replica even
when the observer missed death and respawn during a process transfer. The
private life ID stays on the server. Animated updates require peers that
read payload v2. Pose-only updates, controls and outer framing retain v1.

The client stages motion with the pose and uses one set of interpolation
anchors. `CharacterMotionPlayer` samples an exact rig by tick. Remote actors
use the full affine pose. Local actors use the latest committed correction,
which supplies translation without orientation. Death hides the character
and gear. Visual root offsets never move the gameplay body or issue effects.
See the [motion contract](../character-motion.md) and
[ADR 0074](../architecture/0074-character-motion.md).

## Verification

Used `tools/windows_dev.ps1 cmake --build --preset windows-debug` with
`--parallel 2` for Tests, ReplicationProbe, ServerMovementTests,
SeamlessWorldTests, CharacterAnimationTests and CharacterAppearanceTests.
Listed the selected CTests and ran with `--output-on-failure --no-tests=error`.
Logs and JUnit reports are under the ignored `out/M06e-work/` directory.

| Profile | Result | Report |
| --- | --- | --- |
| Windows Debug replication and regional integration | 9/9 in 32.75 s | `windows-replication.xml` |
| Windows Debug playback and affected integration | 10/10 in 22.90 s | `windows-motion.xml` |
| WSL Ubuntu Clang ASan and UBSan | 12/12 in 36.49 s | `wsl/tests.xml` |

The Windows selections cover 16 distinct checks. The first covers wire,
replication, separate-process replication, adversity, gameplay lifecycle,
transfer, regions, region process and seamless world. The second repeats
the last three with playback and adds interpolation, interest, prediction,
combat client, animation, appearance and CPU scene viewport. WSL covers
these same 12 Core and regional checks after excluding the Windows viewport,
separate-process replication, gameplay lifecycle and transfer. Leak detection
and sanitizer halt on error were enabled. See `wsl-checks.sh` and `wsl-driver.sh`.

* Mixed payloads, malformed input, cache loss, stale ticks, affine fallback
  and motion changes at interpolation boundaries are covered. A full
  32-actor replacement uses 4050 framed bytes. A smaller burst that cannot
  admit the candidate rejects without spending replica IDs.
* Real Server children and authenticated clients exercise coalesced life
  replacement, movement corrections, blocked and activated cells, a 1024 m
  origin shift and NPC pursuit. The near and far worlds use the reloaded
  licensed strip with a test-only idle root offset. A socket-mounted cube
  checks attachment position separately in asset and publication space.
* The first connected playback run failed six attachment comparisons
  (`windows-connected.xml`). The expectation assumed an unrotated actor.
  Using the independent native rotation and scale with the analytic clip
  offset fixed the expectation. The original `1e-9` tolerance stayed in place.
  The targeted rerun passed (`windows-connected-rotation.xml`), followed by
  both final playback selections.

Renderer, shaders and frame ownership are unchanged. Reuse the M06c/d GPU
results for those paths. No new GPU or manual UI qualification was run.
Existing ignore rules cover generated output and the local roadmap.

## Next

M06e passes. M06f defines actor, mesh and animation LOD, visibility rules,
error thresholds and budgets. M06g covers saved authoring and connected
crowd acceptance. Full REQ-M06 remains NOT_RUN. Manual UI remains paused.
