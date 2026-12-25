# 23a. Named input actions

2026-12-25. Started on clean `main` at `6688ca9` after
[22d](22d-play-acceptance.md). First of the [six input and HUD checkpoints](../roadmap/input-hud-plan.md).

## Delivered

[ADR 0079](../architecture/0079-input-actions.md) and the
[action contract](../input-actions.md) define two additive C++ APIs.
Core owns a bounded catalog, consecutive ticks, ordered input changes and
replayable frames. A rejected call leaves the next tick and held levels
available for correction. Client maps keyboard and mouse controls from the
existing raw tick snapshot. Several controls may hold one action. Rebinding
preserves unaffected holds and suppresses reassigned controls already down.

The 23rd [FeatureWorld](../featureworld.md) case records a press, hold,
repeat and release. Replaying those frames advances a prepared cube from
X = -4 to -3, -2, -1 and -1. Authored state stays unchanged. The case owns
its inputs. SceneRunner still rejects external `--input` for FeatureWorld.
The manifest tracks Core injection separately from Client bindings.

The changes introduce no persisted configuration, recording format, Lua or
wire change. The earlier [frame loop](../frame-loop.md) continues to merge
zero-tick captures and consume edges on the first simulation tick. There is no
second clock or automatic dispatch to gameplay.

## Verification

Used `tools/windows_dev.ps1` with `cmake --build --preset windows-debug`
for Tests, FeatureWorldTests and SceneRunner. The retained WSL Ubuntu
`linux-asan-ubsan` build used the same targets with leak detection. Selected
CTest names from `--show-only` with `-R`, `--no-tests=error`,
`--output-on-failure` and absolute JUnit destinations under `out/23a-work/`.

| Profile | Selected results | Evidence |
| --- | --- | --- |
| Windows Debug | 5/5 in 8.65 s. Core input actions, Client input and frame, FeatureWorld, dependency boundary | `debug.xml` |
| Windows Debug | 2/2 in 31.20 s. FeatureWorld process and scene qualification | `catalog.xml` |
| WSL Clang ASan and UBSan | 5/5 in 5.14 s. Same five CPU checks as Windows | `wsl/tests.xml` |

The FeatureWorld process check passed again in 20.92 s after clarifying the
runner's external input rejection message (`cli-final.xml`). Contract,
repository, formatting and whitespace checks passed.

The existing ignore rules cover generated builds, verification output and
the local roadmap. No native window, graphics or packaging changes were made.
Manual UI testing remains paused. The tests use device-free input. Release
and exported gameplay checks belong to the integrated checkpoints.

## Next

23b connects the focused play session, terminal and Lua. Use the retained
play scheduler and preserve exact retry semantics, including the original
action input on each operation. Separate text fields, modal controls and
editor shortcuts from gameplay. Live input supplies intent only. Full
REQ-23 remains NOT_RUN.
