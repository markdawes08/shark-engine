"""Prepare a fresh FeatureWorld beacon project and exercise its controls silently."""
import argparse
import json
from pathlib import Path
import shutil

from terminal_authoring import Author, ROOT, import_asset, refresh, require


PROJECT = "Audio.sharkproject"
CAMERA = "24ab0000-0000-4000-8000-000000000004"
CLIP = "24ab0000-0000-4000-8000-00000000000a"
SIDECAR = "assets/beacon.wav.sharkasset"
TARGET = {"id": "development", "side": "client"}


def prepare(author_path, output):
    output.mkdir(parents=True, exist_ok=False)
    for relative in (PROJECT, "scenes/Audio.sharkscene", "assets/beacon.wav", SIDECAR,
                     "scripts/beacon.lua", "scripts/beacon.lua.sharkasset", "LICENSE"):
        destination = output / relative
        destination.parent.mkdir(exist_ok=True)
        shutil.copyfile(ROOT / "assets/FeatureWorld/Audio" / relative, destination)

    with Author(author_path, output, []) as host:
        host.call("project.open", {"path": PROJECT})
        refresh(host, [SIDECAR])
        imported = import_asset(host, CLIP, TARGET)
        revision = host.call("project.status")["revision"]
        idle = host.call("scene.physics", {"op": "status"})
        start = host.call("scene.physics", {
            "op": "start", "owner_scope": idle["owner_scope"],
            "expected_generation": idle["generation"], "expected_revision": revision,
            "camera": CAMERA, "target": TARGET})
        session = start["session_id"]
        observations = {"start": start["audio"]}
        tick = 0
        # Let the spatial pulse decay before playing the local reply.
        for sequence, (label, count, action) in enumerate((
                ("beacon", 1, None), ("decay", 8, None), ("tail", 8, None), ("fade", 8, None),
                ("quiet", 4, None), ("reply", 1, "primary"), ("pause", 1, "jump"),
                ("resume", 1, "jump"), ("stop", 1, "interact")), 1):
            events = [{"action": action, "edge": edge} for edge in ("press", "release")] if action else []
            step = host.call("scene.physics", {
                "op": "step", "session_id": session, "sequence": str(sequence),
                "expected_tick": str(tick), "ticks": count, "input": events})
            tick += count
            require(step["success"] and step["tick"] == str(tick), f"Step failed: {step}")
            observations[label] = step["audio"]
        host.call("scene.physics", {"op": "stop", "session_id": session})
        require(host.call("scene.physics", {"op": "status"})["audio"] is None,
                "Audio remained active after stop")
        require(host.call("project.status")["revision"] == revision, "Play changed the source")
        host.call("project.close")
    return {"project": str(output / PROJECT), "camera": CAMERA, "clip": CLIP,
            "key": imported["outcome"]["summary"]["root_key"], "audio": observations}


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--author", type=Path, required=True, help="Path to SharkAuthor")
    parser.add_argument("--output", type=Path, required=True, help="New project directory")
    args = parser.parse_args()
    print(json.dumps(prepare(args.author.resolve(strict=True), args.output.resolve()), indent=2))
