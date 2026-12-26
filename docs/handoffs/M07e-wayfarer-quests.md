# M07e. Wayfarer quests and loot

2026-12-26. Started on clean `main` at `e9425d8` after
[M07d](M07d-wayfarer-equipment.md). See [ADR 0094](../architecture/0094-wayfarer-quests.md),
the [quest contract](../wayfarer-quests.md) and [M07 plan](../roadmap/reference-game-plan.md).

## Delivered

The regional owner supports passive NPCs, givers and enemies. A committed
interaction lets the player accept a quest. Only the lethal attacker earns
credit. Death removes the enemy's body and replica. Respawn requires a
ready footprint after 60 ticks and gives the same world entity a fresh
target, body and grant. Player combat and passive NPCs keep their prior roles.

Capture `QuestChange` on the successful tick. Retain it while prior inventory
work settles, then prepare and keep the exact request. A claim pays the saved
reward and records completion in one transaction. Full bags preserve earned
progress. The new inventory payload reads alongside v1 and v2 under schema
5. Older servers cannot read v3. Only test databases were written. Co-located
cut v6 includes the enemy lifecycle, events, requests and historical outcomes.

The [manifest](../coverage/requirements.json) adds the quest feature,
regional event observation, acceptance, credit and claim, and extends Lua
rule coverage. These use the authenticated server fixtures. The Editor and
terminal still share the original catalog authoring service.

## Verification

Used the existing Windows Debug build through `tools/windows_dev.ps1` and
the retained WSL2 Ubuntu `linux-asan-ubsan` build. Local logs are under
`out/M07e-work/`. The focused Windows command for the new behavior is
`ctest --preset windows-debug -R '^shark\.(wayfarer\.quests|storage\.inventory)$' --no-tests=error --output-on-failure`.

- Windows Debug storage passed 5/5 in 60.58 s (`durable.xml`), covering
  inventory, ownership, recovery, migration and recovery processes.
  Inventory tests exercise multiple kills, partial capacity, a lost commit
  response, reopen, receipt expiry and a maximum-size journal.
- The initial connected case passed. When extended to cover handoff, its
  helper incorrectly requested a new grant during the freeze
  (`crossing-test.log`). The corrected case uses the captured grant and
  verifies rejection. It passed in 0.75 s (`handoff.xml`), including an
  outstanding bag write, two strikes on the lethal tick, credit through
  writer transfer, disconnect during claim, exact retry and fresh respawn.
- Windows regressions passed 15/15 in 34.24 s (`regression.xml`), including
  dependency boundaries, entry, equipment, movement, combat, lifecycle,
  regions, transfer, child process and image, inventory, migration, Lua
  combat rules and combat client. Scene qualification passed in 12.68 s
  (`coverage.xml`).
- WSL2 ASan and UBSan passed 13/13 in 31.93 s (`wsl-checked/tests.xml`)
  across the boundary, four Wayfarer cases, combat, lifecycle, regions,
  transfer, region image, inventory, ownership and recovery.

The connected case uses an in-memory catalog with the Snow Pass rules and
two authenticated loopback players on one regional owner. The host must
capture events before the next tick. Unsubmitted events do not survive
process loss. The portable child image, authoring schema, graphics, audio
and packages are unchanged. Manual UI and listening remain paused.
Existing ignore rules cover the generated outputs.

## Next

M07f adds two-player trade. Check both current writers, both offers and
confirmations, bag revisions and complete capacity in one exchange.
Preserve claimed quests, equipped references and original receipts through
disconnect and uncertainty. Full REQ-M07 remains NOT_RUN.
