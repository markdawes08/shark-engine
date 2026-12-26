"""Create a small Wayfarer project using the public authoring protocol."""
import argparse
import json
from pathlib import Path

from terminal_authoring import Author, mutate, publication, require, save


PROJECT = "Wayfarer.sharkproject"
GIVER = "71000000-0000-4000-8000-000000000005"
TARGET = "71000000-0000-4000-8000-000000000006"
RATION = "70000000-0000-4000-8000-000000000001"


def prepare(author_path, output):
    output.mkdir(parents=True, exist_ok=False)
    (output / "scenes").mkdir()

    with Author(author_path, output, []) as host:
        created = host.call("project.create", {
            "path": PROJECT, "scene_path": "scenes/SnowPass.sharkscene", "name": "Wayfarer",
            "project_id": "71000000-0000-4000-8000-000000000001",
            "world_id": "71000000-0000-4000-8000-000000000002",
            "scene_id": "71000000-0000-4000-8000-000000000003"})
        require(created["success"], "Could not create Wayfarer")
        for receipt in created["published"].values():
            publication(receipt)
        mutate(host, {"type": "batch", "batch": {
            "id": "71000000-0000-4000-8000-000000000004", "commands": [
                {"type": "create_entity", "entity_id": GIVER, "name": "Warden Mira"},
                {"type": "create_entity", "entity_id": TARGET, "name": "Frost wolf",
                 "transform": {"translation": [12, 0, 0], "rotation": [0, 0, 0, 1], "scale": [1, 1, 1]}}
            ]}})
        save(host)
        source = host.call("wayfarer.read")
        require(source["revision"] is None, "Expected a new catalog")
        require({GIVER, TARGET} <= {npc["id"] for npc in source["npcs"]},
                "Snow Pass is missing the quest giver or target")
        catalog = source["catalog"]
        catalog["items"] = [
            {"id": RATION, "name": "Trail ration", "slot": "none", "stack_limit": 10, "power": 0},
            {"id": "70000000-0000-4000-8000-000000000002", "name": "Iron axe",
             "slot": "weapon", "stack_limit": 1, "power": 6},
            {"id": "70000000-0000-4000-8000-000000000003", "name": "Snowhide coat",
             "slot": "armor", "stack_limit": 1, "power": 3},
        ]
        catalog["quests"] = [
            {"id": "70000000-0000-4000-8000-000000000004", "name": "Clear the snow pass",
             "giver": GIVER, "target": TARGET, "count": 1, "reward_item": RATION, "reward_count": 2},
        ]
        require(host.call("wayfarer.validate", {"catalog": catalog})["valid"], "Invalid catalog")
        saved = host.call("wayfarer.write", {
            "catalog": catalog, "expected_revision": source["revision"]})
        publication(saved["publication"])
        host.call("project.close")
        host.call("project.open", {"path": PROJECT})
        reopened = host.call("wayfarer.read")
        require(reopened["catalog"] == catalog and reopened["revision"] is not None,
                "Saved definitions changed on reopen")
        host.call("project.close")
    return {"project": str(output / PROJECT), "path": saved["path"],
            "publication": saved["publication"], "catalog": reopened["catalog"]}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--author", type=Path, required=True, help="Path to SharkAuthor")
    parser.add_argument("--output", type=Path, required=True, help="New project directory")
    args = parser.parse_args()
    print(json.dumps(prepare(args.author.resolve(strict=True), args.output.resolve()), indent=2))
