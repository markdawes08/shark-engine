# M07d. Wayfarer equipment

2026-12-26. Started on clean `main` at `98158cf` after
[M07c](M07c-wayfarer-inventory.md). See [ADR 0093](../architecture/0093-wayfarer-equipment.md),
the [equipment contract](../wayfarer-equipment.md) and the
[M07 checkpoints](../roadmap/reference-game-plan.md).

## Delivered

A weapon and armor each reference one owned stack in the original bag.
Server preparation resolves the slot and power. The store checks the actual
owner, writer, stack, revision and operation history. Removing or replacing
equipment works in a full bag. Existing schema 5 bags start unequipped.
Version 2 inventory payloads retain equipment and its history. Older servers
reject those rows. Only test databases were written.

The persistent regional owner takes the latest drained, committed equipment
into each combat tick. Snow Pass uses 10 base damage plus weapon power minus
armor power, limited to 1 through 25. The real two-player case dealt 13 with
the axe and coat, then 7 after removing the axe. The launch decision of an
existing projectile survived removal. Replaying a past equip did not restore
the weapon. Co-located cuts v5 record power and pending equipment operations.

An authenticated server can publish a full visual view for the recipient or
a visible target. Frame kind 15 carries the recipient binding, target life,
visual revision and public definitions. Client mappings resolve both items
through the existing CharacterAppearance. The host owns publication timing
and local asset mappings. There is no new launcher or player UI. The portable
child profile is unchanged.

## Focused verification

Selected evidence is in `out/M07d-work/`. Windows used
`tools/windows_dev.ps1` with `cmake --build --preset windows-debug` for
ServerMovementTests, StorageTests, StorageRecoveryTests, StorageRecoveryProbe,
Tests, CharacterAppearanceTests, SceneRunner, CoreLuaTests and ScriptRuntimeTests.
The first connected test build lacked a direct inventory header after include
sorting (`build.log`). Adding the include fixed compilation (`linked.log`).
The new test runs with `ctest --preset windows-debug -R '^shark\.wayfarer\.equipment$' --no-tests=error --output-on-failure`.

- Windows Debug passed 20/20 in 86.13 s (`selected.xml`). The selection covers
  boundary, Lua, script runtime, entry, inventory, equipment, combat, lifecycle,
  regions, transfer, ownership, worker and crash recovery, character appearance,
  wire, transport, mTLS, session and rule evaluation. Scene qualification
  passed in 11.68 s (`coverage.xml`) with the four new commands and updated
  combat Lua coverage.
- WSL2 Ubuntu `linux-asan-ubsan` passed 14/14 in 29.43 s
  (`wsl-checked/tests.xml`). These repeat the boundary, Wayfarer, combat,
  region, transfer, inventory, ownership, recovery, appearance, wire, mTLS and
  Lua combat rule checks under sanitizers.
- The new appearance checks use CPU rig evaluation and prepared assets.
  Rendering, device backends, authoring formats, package edges and dependency
  locks are unchanged. Manual UI and audible checks remain paused. Existing
  ignore rules cover the generated outputs.

## Next

M07e connects quest progress and loot to committed combat outcomes. Preserve
the original reward identity through disconnects, retries, a full bag and
uncertain commits. Keep death and respawn under the existing life owner.
Full REQ-M07 remains NOT_RUN.
