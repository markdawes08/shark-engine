# M07c. Wayfarer inventory

2026-12-26. Started on clean `main` at `df402cc` after
[M07b](M07b-wayfarer-entry.md). See [ADR 0092](../architecture/0092-wayfarer-inventory.md),
the [inventory contract](../wayfarer-inventory.md) and the
[M07 checkpoints](../roadmap/reference-game-plan.md).

## Delivered

Each character gets a 16-slot bag. The trusted Wayfarer host resolves item
grants against the catalog. Players can request inspection, split and merge.
Grants fill partial stacks first and fail in full if the remaining units will
not fit. Item IDs come from the catalog. Stack IDs belong to the character.

The regional owner checks the live session and persisted writer. A pending
operation keeps its ticket and original request through a co-located handoff.
Reconnect fences old delivery. Retrying the identical request returns its
original result, including a rejected operation and its historical bag.
The store retains eight outcomes per character and rejects expired sequences.

Ordinary open requires schema 5. Use [offline migration](../durable-maintenance.md)
with a verified backup for schemas 1 through 4. Existing balances, writers and
last cuts survive the upgrade. Bags start empty. Only test databases were
migrated. The player wire format and portable child image have not changed.
This checkpoint delivers server APIs. M07i owns the connected bag controls.

## Focused verification

Evidence is in `out/M07c-work/`. Windows Debug used `tools/windows_dev.ps1`
and incremental `cmake --build --preset windows-debug` for the affected
storage tests and probes, SharkWayfarerServer, ServerMovementTests and
SceneRunner (`build-storage.log`, `build-game.log`). To rerun just the two new
tests use `ctest --preset windows-debug -R '^shark\.(storage|wayfarer)\.inventory$' --no-tests=error --output-on-failure`.

- Windows passed 20 distinct selected checks after one test correction.
  The storage group passed 13/14 in 168.09 s (`storage.xml`). The crash probe
  still expected schema 4 in the hot journal scenario. Updating the expected
  SQLite header to 5 passed the same `shark.storage.process` in 6.17 s
  (`header.xml`). Coverage includes all four upgrade paths, a populated
  schema 4 writer and cut, backup and restore, corrupt payloads, partial
  capacity, stale revisions, expired retries and uncertain commits.
- Boundary, Wayfarer entry and inventory, regions and transfer passed 5/5 in
  10.00 s (`game.xml`). The connected case uses loopback mTLS and the real
  worker with a grant in flight during reconnect or regional handoff.
  Scene qualification passed in 4.01 s (`coverage.xml`), including the four
  new command mappings.
- WSL2 Ubuntu `linux-asan-ubsan` passed 11/11 in 93.86 s
  (`wsl-checked/tests.xml`). The selection covers boundary, both Wayfarer
  cases, server transfer and storage store, inventory, regional ownership,
  transactions, recovery, migration and migration process. These checks
  overlap the Windows selection.
- Pinned C++ formatting, contract self-tests, repository checks and Git
  whitespace checks passed. The link checker initially interpreted the CTest
  pattern as Markdown. Escaping its dots fixed the example.

This server and storage change leaves presentation, packaging and dependency
edges unchanged. No device, packaging or full release run was needed. Manual
UI and audible checks remain paused. Existing ignore rules cover the outputs.

## Next

M07d adds equip and unequip, server modifiers and replicated visual choices.
Resolve owned stacks under the same writer. Keep appearance visual and
server effects authoritative. Full REQ-M07 remains NOT_RUN.
