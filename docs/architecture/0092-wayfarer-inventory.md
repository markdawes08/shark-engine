# ADR 0092. Durable Wayfarer inventory

Accepted on 2026-12-26 for [M07c](../roadmap/reference-game-plan.md).

## Decision

Keep item definitions in Wayfarer. The trusted game host resolves a grant
against the catalog. A player's typed bag intent has no grant option. Keep
ownership, stack allocation, revision checks and atomic mutation in the
existing Server Store behind the same worker and regional admission as
[character entry](0091-wayfarer-entry.md).

Use 16 slots for the initial bag. Stack IDs and operation numbers are
nonwrapping and scoped to the durable character. The existing [transfer
service](0017-atomic-durable-transactions.md) has its own account-wide
sequence and one implicit item. Converting those balances to catalog items
would require a definition and ownership policy that the old data lacks.

A single row contains a checkpoint, the last eight requests and their outcomes,
and the resulting bag. Replaying that short window on open validates outcomes
and reconstructs historical replies within the existing SQLite limits.
Full bags reject an entire grant. Retrying it after space becomes available
still returns the original rejection. The [inventory contract](../wayfarer-inventory.md)
defines command admission and recovery.

## Compatibility

Ordinary open requires schema 5. The [offline migration](0019-durable-maintenance.md)
adds an empty inventory table after preserving the complete registry,
economic history and ownership cuts. Backup equality includes inventory history.
Always keep the verified pre-upgrade backup. Earlier builds reject schema 5.

Co-located region cut encoding advances to version 4 to bind the route kind,
complete pending inventory request and outcome. This encoding identifies a
retained cut within a running host. It does not change the portable child image,
player wire or source formats. M07d adds equipment. Quest issuance, atomic
trade and client controls remain separate checkpoints.
