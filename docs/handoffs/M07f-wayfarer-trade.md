# M07f. Wayfarer trade

2026-12-26. Started on clean `main` at `549af1c` after
[M07e](M07e-wayfarer-quests.md). See [ADR 0095](../architecture/0095-wayfarer-trade.md),
the [trade contract](../wayfarer-trade.md) and [M07 plan](../roadmap/reference-game-plan.md).

## Delivered

Two authenticated players can offer all or part of one unequipped stack
each. An edit clears both confirmations. A disconnect or new combat life
invalidates previous consent. After submission one retained worker ticket
covers both accounts, including through a regional cut and reconnect.
The trusted host drains the outcome without granting either session access
to the other's bag.

The store checks both writers, quantities, stack definitions, revisions
and available space. It commits both bags and both receipts together.
Neither player can spend an item twice by repeating a request. Schema 5
supports v1 through v4 inventory payloads. A v4 row requires the new reader.
Cut v7 captures the complete trade, both original bindings and the result.
Drafts are temporary. Save the original request for uncertain retries.
See the [manifest](../coverage/requirements.json) for the trade feature
and open, offer, confirm, cancel and take coverage.

## Verification

Used the existing Windows Debug build through `tools/windows_dev.ps1` and
WSL2 Ubuntu `linux-asan-ubsan`. Logs are under `out/M07f-work/`. The focused
Windows command after building ServerMovementTests and StorageTests is
`ctest --preset windows-debug -R '^shark\.(wayfarer\.trade|storage\.inventory)$' --no-tests=error --output-on-failure`.

- The first build found a type name shared with the process image. Renamed
  the borrowed connection to TradePeer. The rebuilt targets passed.
- Windows storage passed 6/6 in 72.75 s (`storage-tests.xml`). This covered
  inventory, ownership, store, migration, recovery and recovery processes.
  The trade cases inject failure between bag writes and after commit, reopen
  and retry. Full bags, equipped gear, claimed quests, forged ownership,
  stale writers and independent receipt expiry are covered.
- Windows connected and consumer checks passed 13/13 in 45.87 s
  (`regression.xml`). These covered five Wayfarer cases, regions, handoff,
  process and image, characters, transactions, dependency boundaries and
  scene qualification. The trade case uses two loopback mTLS sessions,
  crosses a boundary with the ticket retained, reconnects and retries the
  original exchange under the new writer.
- WSL2 ASan and UBSan passed 12/12 in 30.94 s (`wsl-checked/tests.xml`) for
  boundary, Wayfarer, regions, transfer, image, inventory, ownership and
  recovery. After guarding draft access by thread and adding a concurrent
  reward case, the final trade test passed on Windows (1.02 s, `reward.xml`)
  and WSL (1.35 s, `wsl-reward/tests.xml`). The reward won its sequence.
  Both offered stacks remained with their owners.

The fixture uses one persistent co-located world and test databases. The
portable child image and player protocols are unchanged. Client controls
follow in M07i and the two-client loop in M07j. Graphics, packages, manual
UI and listening were outside this server change. Manual checks remain
paused. Existing ignore rules cover generated files and the local roadmap.

## Next

M07g adds party membership, visibility through handoff and bounded
authenticated chat. Keep player commands on the existing live session
sequence and check actual recipient access. Full REQ-M07 remains NOT_RUN.
