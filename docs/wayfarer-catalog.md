# Wayfarer items and quests

In [Snow Pass](../assets/Wayfarer/Wayfarer.sharkproject), Warden Mira asks
the player to defeat a frost wolf for two trail rations. The catalog also
defines an iron axe and a snowhide coat. M07a provides the source content
and editing tools. [M07e](wayfarer-quests.md) connects the quest and its
reward to server combat and inventory.

## Create a fresh example

With a Windows Debug build of SharkAuthor, run this from the repository root.

```powershell
.tools/venv/Scripts/python.exe -B examples/wayfarer.py --author build/windows-debug/bin/SharkAuthor.exe --output out/my-wayfarer
```

Use a new output directory each time. The [example](../examples/wayfarer.py)
creates the project and scene through the public protocol, saves the two
named entities and writes the catalog. It closes the project, reopens it
and checks the saved definitions. The same sources are in
[assets/Wayfarer](../assets/Wayfarer/).

## Edit in the Editor

Open the generated `Wayfarer.sharkproject` and select **Wayfarer**.
Choose **Open catalog**, add or select an item, then select its slot and
set its stack limit or power. Add a quest and choose a giver, target,
defeat count, reward item and quantity. Replace a quest's reward before
removing an item it uses. Choose **Validate**, then **Write catalog**.

Save any scene edits before writing. Reload a clean catalog to refresh
the NPC list after scene edits. A changed draft blocks Play and prompts
on close. Scene Save and undo leave the catalog alone. Discard drops
local edits and cannot reverse a published file.

## Edit from a terminal

Use a retained [SharkAuthor session](authoring-protocol.md) and open the
project with its owning scene. Check `protocol.discover` for capability
`wayfarer`, the full object schemas and examples. Use requests with IDs
to receive file revisions and publication results.

| Method | Parameters | Result |
| --- | --- | --- |
| `wayfarer.read` | `{}` | Fixed path, complete catalog, NPC choices with IDs and names, and an opaque revision. A missing file gives an empty catalog and null revision. |
| `wayfarer.validate` | `catalog` | `{"valid":true}` after checking all definitions against the current scene. No write or token change. |
| `wayfarer.write` | Complete `catalog` and `expected_revision` | Path, replacement revision and a publication receipt with byte count and durability. |

Keep one outstanding revision per open project. Each successful read with
a reply and each write replace it. Use null only for creation. A token
from another session, an older observation or an externally changed
file cannot replace the current bytes. Project and saved scene changes
also block writes. Stop offline play, save the scene and resolve conflicts
before publishing. The service rejects a path shared with a declared
project or scene file, including case aliases.

If a receipt is lost, read again and compare the **entire** submitted
catalog. A matching file confirms the current definitions only. The
original flush result is unknown. The Editor freezes the draft until
**Reconcile write** observes a match or the user discards it. A conflict
leaves the file untouched. Preserve any draft before reloading.

## Source format

`Wayfarer.sharkgame` is one UTF-8 JSON file at the project root, at most
32 KiB. Version 1 requires `format` equal to `shark.wayfarer`, integer
`schema_version` equal to 1, the active `project_id` and `scene_id`, and
the ordered `items` and `quests` arrays. See the [complete example](../assets/Wayfarer/Wayfarer.sharkgame).
Other versions, unknown or duplicate fields and invalid IDs reject.

- Up to 32 items and 16 quests share one unique set of canonical UUIDv4
  definition IDs. Each row has an `id` and a nonblank `name` of 1 to 64 UTF-8
  bytes without control characters. Names may repeat.
- Items require `slot`, `stack_limit` and `power`. Slot `none` allows stacks
  of 1 to 999 and requires zero power. A `weapon` or `armor` has a stack limit
  of one and power from 0 to 100.
- Quests require distinct `giver` and `target` entity IDs, a `count` of 1 to
  100 defeats, a catalog `reward_item` ID and a positive `reward_count` that
  fits in one stack. All counts and power are integers.
- Each named authored entity is a candidate NPC. The reference profile
  accepts scenes with up to 1,024 entities for a bounded reply. A deleted
  NPC can still appear in a saved quest. Read that file, select a valid
  replacement, then validate and write. Other malformed source must be
  repaired before it can be read.

[ProjectFiles](project-files.md) publishes both tables together under
the retained root lock. Cooperating writers must respect that lock.
Saving the scene and saving the catalog are separate operations.
[Game definitions](../games/wayfarer/include/shark/wayfarer/catalog.hpp)
carry no live character identity, item ownership or authority to issue rewards.
