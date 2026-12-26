# ADR 0090. Wayfarer reference game

Accepted on 2026-12-25 for [M07a](../roadmap/reference-game-plan.md).

## Decision

Keep the sample's typed definitions and rules in `games/wayfarer`.
`SharkWayfarer` depends on EngineCore for identity, names and errors.
The new `reference` build domain is available to the authoring hosts through
a private EngineTools dependency. The graph checker examines SharkWayfarer
itself and rejects a reverse dependency from Core, Runtime or Server. M07a
requires neither a client nor a server to author the game.

EngineTools owns JSON, file access, discovery and the three Wayfarer
methods. The native Editor and SharkAuthor call that one service through
the existing retained project owner. A local source operation has no
authenticated player, inventory, reward or administration capability.

## Why one file

A quest can change its reward in the same edit that retires an item.
Validating both tables and replacing a single file lets the change succeed
or fail together. A missing file starts an empty draft. A read of an
existing file checks its internal consistency while allowing a missing NPC
to be repaired after a scene edit. Validation and publication both require
the NPCs to exist. The file binds to the project and scene because a bare
authored ID has meaning only within its scene.

This is one small reference catalog per project. Scene save and catalog
publication remain separate. Character progress, owned stacks and trades
will require authenticated server rules and the existing durable transaction
contracts. See the [file and recovery contract](../wayfarer-catalog.md).
