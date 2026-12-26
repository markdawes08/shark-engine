# M07b. Wayfarer character selection and reconnect

2026-12-25. Started on clean `main` at `80d47a0` after
[M07a](M07a-wayfarer-catalog.md). See [ADR 0091](../architecture/0091-wayfarer-entry.md),
the [entry contract](../wayfarer-entry.md) and the
[M07 checkpoints](../roadmap/reference-game-plan.md).

## Delivered

Wayfarer lists only characters owned by the authenticated account. The client
chooses a character from a revisioned roster and receives a ready session and
an initial combat snapshot on the same connection. The server resolves the
exact prepared regional actor. A retained ownership operation blocks entry
until its receipt is taken. Ordinary pending saves can coexist with roster reads.

Only a fresh session can restore a detached actor. A stale socket returning to
the tick inventory no longer marks the player attached. Reconnect preserves
health, pose, cooldown and death timing. If the reply cannot queue after bind,
the server attempts to revoke the new session. The host retains the failure
report and can resume the same actor after detach.

This increment provides host and client libraries. It assumes a provisioned
world and a retained regional owner. The engine executables and packages have
no new launch mode. Connected HUD, separate player processes and the complete
game loop remain later M07 steps. Manual UI and audible checks remain paused.

## Focused verification

Local evidence is in `out/M07b-work/`. The final results cover 18 distinct
Windows checks and 11 WSL checks, with overlap across platforms. Windows
used `tools/windows_dev.ps1` with `cmake --build --preset windows-debug`
for SharkWayfarerServer, ServerMovementTests, StorageCharacterTests,
StorageTests, Tests and SceneRunner. The final regional and storage rebuild
is in `settled.log`. Run the connected case with `ctest --preset windows-debug
-R '^shark[.]wayfarer[.]entry$' --no-tests=error --output-on-failure`.

- Windows passed eight network, roster and boundary checks in 29.49 s
  (`base.xml`) and six entry, movement, combat, lifecycle, region and transfer
  checks in 13.16 s (`integration-tests.xml`). After adding ownership and
  late-socket checks, entry, regions, transfer, regional ownership and character
  storage passed (`settled-cases.xml`).
  The fixture uses real loopback mTLS, SQLite, native physics and two resident
  cells. It covers competing sessions, foreign and stale selection, an unprepared
  character, a full outbound queue and reconnect while living or dead.
- Windows server closure timed out twice at 30 s (`queue.xml`, `server-closure.xml`).
  All 53 direct cases passed in 29.42 s. Using project-local TEMP and TMP
  passed the unchanged CTest in 27.53 s (`closure-scratch.xml`). Scene
  qualification passed in 11.93 s (`coverage.xml`).
- The first Windows storage dependency run timed out after four cases at
  240 s (`settled-cases.xml`). All five cases passed with project-local TEMP
  and TMP in 140.21 s (`storage-scratch.xml`) under the same timeout.
- WSL2 Ubuntu ASan/UBSan passed eight network, boundary, storage, region and
  entry checks in 30.79 s (`wsl-checked/tests.xml`). The final entry, region,
  transfer, storage and boundary selection passed 5/5 in 27.33 s
  (`wsl-settled/tests.xml`). Both sanitizer runtimes appear in the three new
  entry objects and the changed character and region objects (`instrumentation.log`).
  Server closure and storage dependency configurations passed in 3.73 s and
  85.58 s (`wsl-closure/tests.xml`, `wsl-storage/tests.xml`).
- Pinned formatting, contract self-tests, repository and Git whitespace
  checks passed. Existing ignore rules cover all generated outputs.
  The manifest and independent coverage inventory include the roster
  and enter commands. These are player operations outside SharkAuthor.

## Next

M07c adds durable inventory with bounded slots, stacking, splitting, merging,
version checks and retry receipts. Keep authored item IDs separate from owned
stacks. Use the current writer and actual session and keep original durable
requests across reconnect. Full REQ-M07 remains NOT_RUN.
