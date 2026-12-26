"""Actual non-TTY authoring pipes, source ownership and bounded query contracts."""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import queue
import subprocess
import struct
import sys
import tempfile
import threading
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from process_runner import run_process

ROOT = Path(__file__).resolve().parents[2]
ARGS = None
REQUEST_BYTES = 65536
RESPONSE_BYTES = 1048576
TIMEOUT = 5
PROJECT = "20000000-0000-4000-8000-000000000001"
SCENE = "20000000-0000-4000-8000-000000000003"
ENTITIES = ["20000000-0000-4000-8000-00000000000" + digit for digit in "4567"]
METHODS = {"protocol.discover", "schema.components", "project.open", "project.status",
           "project.close", "scene.query", "scene.inspect", "scene.continue", "project.create",
           "scene.preview", "scene.mutate", "scene.history", "scene.mutation_status",
           "scene.mutation_outcome", "scene.save", "scene.reload", "text.read", "text.write", "text.release"}
METHODS |= {
    "asset.importers", "asset.metadata.read", "asset.metadata.write", "asset.metadata.release",
    "asset.catalog.status", "asset.catalog.refresh", "asset.catalog.query", "asset.catalog.resolve",
    "asset.cache.status", "asset.cache.query", "asset.cache.inspect", "asset.cache.reload",
    "asset.cache.prune", "asset.cache.clear", "asset.cache.recover",
    "asset.jobs.submit", "asset.jobs.list", "asset.jobs.cancel", "asset.jobs.drain",
    "asset.jobs.take", "asset.jobs.close",
}
METHODS.add("character.prepare")
METHODS.add("scene.run")
METHODS.add("scene.physics")
METHODS |= {"wayfarer.read", "wayfarer.validate", "wayfarer.write"}
METHODS |= {"scene.cell.prepare", "scene.cell.export", "cell.inspect"}
METHODS |= {"prefab.read", "prefab.write", "prefab.capture", "prefab.prepare",
            "prefab.instantiate", "prefab.release", "prefab.release_preparation"}


def unique(pairs):
    result = {}
    for key, value in pairs:
        if key in result:
            raise ValueError("Duplicate response key: " + key)
        result[key] = value
    return result


def request(method, params=None, identity=1):
    return {"jsonrpc": "2.0", "protocol_version": 1, "id": identity,
            "method": method, "params": params or {}}


def encoded(value):
    return json.dumps(value, ensure_ascii=False, separators=(",", ":")).encode("utf-8")


def decode(line):
    assert line and len(line) <= RESPONSE_BYTES + 1 and line.endswith(b"\n"), line[:1024]
    assert not line.startswith(b"\xef\xbb\xbf") and not line.endswith(b"\r\n"), line[:1024]
    value = json.loads(line.decode("utf-8"), object_pairs_hook=unique)
    assert isinstance(value, dict) and value.get("jsonrpc") == "2.0", value
    assert type(value.get("protocol_version")) is int and value["protocol_version"] == 1, value
    assert set(value) in ({"jsonrpc", "protocol_version", "id", "result"},
                          {"jsonrpc", "protocol_version", "id", "error"}), value
    return value


class PipeClient:
    """One known native child, bounded response queue and explicit EOF/kill cleanup."""

    def __init__(self, cwd, root=None, project=None, *, options=(), timeout=TIMEOUT, env=None):
        command = [str(ARGS.author), "--stdio"]
        if root is not None:
            command += ["--root", str(root)]
        if project is not None:
            command += ["--project", project]
        command += list(options)
        self.timeout = timeout
        self.stderr = tempfile.TemporaryFile()
        self.process = subprocess.Popen(command, cwd=cwd, stdin=subprocess.PIPE,
                                        stdout=subprocess.PIPE, stderr=self.stderr, env=env)
        self.rows = queue.Queue(maxsize=8)
        self.reader_failure = threading.Event()
        self.writers = []
        self.next_id = 1
        self.reader = threading.Thread(target=self._read, daemon=True)
        self.reader.start()

    def _read(self):
        try:
            while True:
                line = self.process.stdout.readline(RESPONSE_BYTES + 2)
                self.rows.put_nowait(line)
                if not line or len(line) > RESPONSE_BYTES + 1:
                    return
        except (OSError, ValueError, queue.Full):
            self.reader_failure.set()

    def send(self, data):
        # Ordinary test requests fit the pipe. Large boundary probes use the
        # bounded writer below so a broken transport cannot hang the test parent.
        assert len(data) <= 2048
        self.process.stdin.write(data)
        self.process.stdin.flush()

    def send_large(self, data):
        failure = []
        def write():
            try:
                self.process.stdin.write(data)
                self.process.stdin.flush()
            except (BrokenPipeError, OSError) as error:
                failure.append(error)
        writer = threading.Thread(target=write, daemon=True)
        self.writers.append(writer)
        writer.start()
        return writer, failure

    def row(self):
        try:
            line = self.rows.get(timeout=self.timeout)
        except queue.Empty as error:
            raise AssertionError("Authoring response deadline expired") from error
        assert not self.reader_failure.is_set(), "Authoring output exceeded supervisor bounds"
        return decode(line)

    def call(self, method, params=None):
        identity = self.next_id
        self.next_id += 1
        self.send(encoded(request(method, params, identity)) + b"\n")
        row = self.row()
        assert row["id"] == identity, row
        return row

    def result(self, method, params=None):
        row = self.call(method, params)
        assert "result" in row, row
        return row["result"]

    def finish(self, expected=0):
        if not self.process.stdin.closed:
            try:
                self.process.stdin.close()
            except BrokenPipeError:
                assert expected != 0, "Successful host closed its input unexpectedly"
        assert self.process.wait(timeout=self.timeout) == expected, self.process.returncode
        self.reader.join(timeout=1)
        assert not self.reader.is_alive() and not self.reader_failure.is_set()
        assert self.rows.get(timeout=1) == b"", "Unexpected trailing authoring output"
        assert self.rows.empty()
        self.stderr.seek(0)
        assert self.stderr.read(4097) == b"", "Protocol requests wrote ordinary/error logs to stderr"

    def close(self):
        if self.process.poll() is None:
            self.process.kill()
        self.process.wait(timeout=1)
        for writer in self.writers:
            writer.join(timeout=1)
            assert not writer.is_alive(), "Input writer survived native child termination"
        self.reader.join(timeout=1)
        assert not self.reader.is_alive(), "Output reader survived native child termination"
        for stream in (self.process.stdin, self.process.stdout, self.stderr):
            if not stream.closed:
                try:
                    stream.close()
                except BrokenPipeError:
                    pass

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.close()


class AuthoringProtocolProcessTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="shark-authoring-pipes-")
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.project = self.root / "caf\u00e9 \u4e16\u754c"
        (self.project / "scenes").mkdir(parents=True)
        self.original = {}
        for relative in ("FeatureWorld.sharkproject", "scenes/FeatureWorld.sharkscene"):
            source = ARGS.project.parent / relative
            self.original[relative] = source.read_bytes()
            (self.project / relative).write_bytes(self.original[relative])

    def tearDown(self):
        for relative, expected in self.original.items():
            self.assertEqual((self.project / relative).read_bytes(), expected, relative)

    def client(self, opened=False):
        return PipeClient(self.root, self.project, "FeatureWorld.sharkproject" if opened else None)

    def finite(self, mode, body, *, opened=False, root=True, expected=0):
        command = [str(ARGS.author), mode]
        if root:
            command += ["--root", str(self.project)]
        if opened:
            command += ["--project", "FeatureWorld.sharkproject"]
        process = subprocess.Popen(command, cwd=self.root, stdin=subprocess.PIPE,
                                   stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        try:
            stdout, stderr = process.communicate(body, timeout=TIMEOUT)
        finally:
            if process.poll() is None:
                process.kill()
                process.wait(timeout=1)
        self.assertEqual(process.returncode, expected, (command, stdout, stderr))
        self.assertEqual(stderr, b"", (command, stderr))
        self.assertLessEqual(len(stdout), RESPONSE_BYTES + 1)
        return decode(stdout)

    def error(self, row, code, engine=None):
        self.assertIn("error", row, row)
        error = row["error"]
        self.assertEqual(error["code"], code, row)
        self.assertIsInstance(error["message"], str)
        self.assertTrue(error["message"])
        self.assertEqual(error["data"]["protocol_version"], 1)
        self.assertIsInstance(error["data"]["context"], dict)
        if engine is not None:
            self.assertEqual(error["data"]["code"], engine, row)

    def test_one_shot_discovery_schema_and_no_tty_cli(self):
        row = self.finite("--request", encoded(request("protocol.discover", identity="one")), root=False)
        self.assertEqual(row["id"], "one")
        discovery = row["result"]
        self.assertEqual(discovery["protocol_version"], 1)
        self.assertEqual(discovery["transport"], {"framing": "newline-delimited-json", "batch": False,
                                                 "notifications": True})
        self.assertEqual(discovery["limits"]["request_bytes"], REQUEST_BYTES)
        self.assertEqual(discovery["limits"]["response_bytes"], RESPONSE_BYTES)
        self.assertEqual(discovery["limits"]["retained_cursors"], 32)
        self.assertEqual(discovery["limits"]["decoded_string_bytes"], 65536)
        self.assertEqual(discovery["limits"]["script_text_bytes"], 32768)
        self.assertEqual(discovery["capabilities"], {"cpu_authoring": True, "device_capture": False,
                                                    "mutations": True, "imports": True,
                                                    "background_jobs": True, "scene_runs": True,
                                                    "standalone_export": False,
                                                    "physics_preview": True, "script_preview": True,
                                                    "offline_play": True, "input_actions": True,
                                                    "play_hud": True, "offline_audio": True,
                                                    "prefabs": True, "world_cells": True,
                                                    "wayfarer": True})
        self.assertEqual({method["name"] for method in discovery["methods"]}, METHODS)
        methods = {method["name"]: method for method in discovery["methods"]}
        play = methods["scene.physics"]
        self.assertEqual(play["offline_play"]["completion"], "synchronous")
        variants = {entry["properties"]["op"]["const"]: entry["properties"]
                    for entry in play["params"]["oneOf"]}
        self.assertIn("jump", play["offline_play"]["default_action_names"])
        self.assertIn("action_names", variants["start"])
        self.assertIn("cancel_input", variants["poll"])
        self.assertEqual({op for op, fields in variants.items() if "input" in fields},
                         {"poll", "single_step", "step"})
        controls = set(variants)
        self.assertTrue({"status", "start", "pause", "single_step", "resume", "poll", "stop"} <= controls)
        self.assertTrue({"play_state", "available_controls", "completed", "success", "last_stop"}
                        <= play["result"]["properties"].keys())
        component_schema = methods["schema.components"]["result"]["properties"]["components"]
        self.assertEqual((component_schema["minItems"], component_schema["maxItems"]), (8, 8))
        fields = methods["scene.query"]["params"]["properties"]["fields"]
        self.assertEqual(fields["maxItems"], 9)
        self.assertIn("script", fields["items"]["enum"])
        for method in discovery["methods"]:
            self.assertTrue(method["params"] and method["result"] and method["example"], method)
            self.assertEqual(method["execution_context"], "cpu_owner_thread")
            self.assertIs(method["requires_open_project"], method["name"].startswith(
                ("scene.", "text.", "asset.", "prefab.", "cell.", "character.", "wayfarer.")))
            self.assertIs(method["requires_project_root"], method["name"] in {"project.open", "project.create"})
        schema = self.finite("--request", encoded(request("schema.components")), root=False)["result"]
        self.assertEqual(schema["components"], discovery["components"])
        components = {value["stable_id"]: value for value in schema["components"]}
        self.assertEqual(set(components), {"shark.name", "shark.transform", "shark.camera", "shark.mesh_renderer", "shark.rigid_body", "shark.script", "shark.audio_source", "shark.audio_listener"})
        self.assertEqual(sum(len(value["properties"]) for value in components.values()), 34)
        for name, value in components.items():
            self.assertEqual(value["version"], 1)
            self.assertEqual(value["required"], name in {"shark.name", "shark.transform"})
            self.assertEqual(value["removable"], name not in {"shark.name", "shark.transform"})
            for prop in value["properties"]:
                self.assertEqual(prop["mutability"], "scene_owner_write")
                self.assertTrue(prop["key"] and prop["type"])
                self.assertIsInstance(prop["constraints"], dict)
                if name == "shark.mesh_renderer" and prop["key"] == "visible":
                    self.assertEqual(prop["type"], "boolean")
                    self.assertIs(prop["default"], True)
                    self.assertEqual(prop["constraints"], {})
                elif name == "shark.rigid_body" and prop["key"] == "is_trigger":
                    self.assertEqual(prop["type"], "boolean")
                    self.assertIs(prop["default"], False)
                    self.assertEqual(prop["constraints"], {})
                elif name in {"shark.audio_source", "shark.audio_listener"} and prop["key"] in {
                        "enabled", "spatial", "looping", "play_on_start"}:
                    self.assertEqual(prop["type"], "boolean")
                    self.assertIs(prop["default"], prop["key"] in {"enabled", "spatial"})
                    self.assertEqual(prop["constraints"], {})
                elif name == "shark.script" and prop["key"] == "enabled":
                    self.assertEqual(prop["type"], "boolean")
                    self.assertIs(prop["default"], True)
                    self.assertEqual(prop["constraints"], {})
                else:
                    self.assertTrue(prop["constraints"])
        for flag in ("--help", "--version"):
            result = run_process([str(ARGS.author), flag], cwd=self.root, timeout=TIMEOUT)
            self.assertEqual(result.returncode, 0, result)
            self.assertFalse(result.timed_out or result.cleanup_errors or result.stderr, result)
            self.assertTrue(result.stdout)
        inspection = self.finite("--request", encoded(request("scene.inspect", {
            "entity_id": ENTITIES[2], "fields": ["name"]})), opened=True)["result"]
        self.assertTrue(inspection["complete"])
        self.assertIsNone(inspection["next_cursor"])
        self.assertEqual(len(inspection["entities"]), 1)
        self.assertEqual(inspection["entities"][0]["name"], "Waypoint \u96ea")

    def test_wayfarer_catalog_revisions_and_project_guards(self):
        path = self.project / "Wayfarer.sharkgame"
        project = {"path": "FeatureWorld.sharkproject"}
        with self.client() as client:
            self.error(client.call("wayfarer.read"), -32000, "conflict")
            status = client.result("project.open", project)
            initial = client.result("wayfarer.read")
            self.assertEqual((initial["path"], initial["revision"]), (path.name, None))
            self.assertEqual(initial["catalog"], {"format": "shark.wayfarer", "schema_version": 1,
                             "project_id": PROJECT, "scene_id": SCENE, "items": [], "quests": []})
            self.assertEqual({npc["id"]: npc["name"] for npc in initial["npcs"]},
                             dict(zip(ENTITIES, ("Root", "Branch", "Waypoint \u96ea", "Root"))))

            item = {"id": "71000000-0000-4000-8000-000000000001", "name": "Token \u96ea",
                    "stack_limit": 5, "slot": "none", "power": 0}
            quest = {"id": "71000000-0000-4000-8000-000000000002", "name": "Patrol",
                     "giver": ENTITIES[1], "target": ENTITIES[2], "count": 1,
                     "reward_item": item["id"], "reward_count": 5}
            catalog = {**initial["catalog"], "items": [item], "quests": [quest]}
            for changes in ({"project_id": SCENE}, {"scene_id": PROJECT}, {"schema_version": 2},
                            {"schema_version": 1.0}, {"items": [item, item]},
                            {"items": [{**item, "slot": "armor"}]},
                            {"items": [{**item, "stack_limit": 2**32 + 1}]},
                            {"quests": [{**quest, "id": item["id"]}]},
                            {"quests": [{**quest, "target": quest["giver"]}]},
                            {"items": [{**item, "price": 1}]}, {"items": [{**item, "power": 256}]},
                            {"items": [{**item, "name": "\u96ea" * 22}]},
                            {"quests": [{**quest, "count": True}]},
                            {"quests": [{**quest, "target": SCENE}]},
                            {"quests": [{**quest, "reward_count": 6}]}):
                with self.subTest(changes=changes):
                    self.error(client.call("wayfarer.validate", {"catalog": {**catalog, **changes}}),
                               -32602)
            self.assertEqual(client.result("wayfarer.validate", {"catalog": catalog}), {"valid": True})
            self.error(client.call("wayfarer.write", {"catalog": {**catalog, "items": []},
                                                      "expected_revision": None}), -32602)
            self.assertFalse(path.exists())
            create = {"catalog": catalog, "expected_revision": None}
            created = client.result("wayfarer.write", create)
            self.assertEqual(created["path"], path.name)
            self.assertIsInstance(created["revision"], str)
            self.assertTrue(created["publication"]["published"])
            self.assertEqual(created["publication"]["bytes"], path.stat().st_size)
            self.assertEqual(json.loads(path.read_bytes(), object_pairs_hook=unique), catalog)
            self.error(client.call("wayfarer.write", create), -32000, "conflict")
            loaded = client.result("wayfarer.read")
            self.assertEqual(loaded["catalog"], catalog)
            self.assertIsInstance(loaded["revision"], str)
            changed = {**catalog, "quests": [{**quest, "count": 2}]}
            update = {"catalog": changed, "expected_revision": loaded["revision"]}
            self.error(client.call("wayfarer.write", {**update, "expected_revision": created["revision"]}),
                       -32000, "conflict")

            idle = client.result("scene.physics", {"op": "status"})
            play = client.result("scene.physics", {
                "op": "start", "owner_scope": idle["owner_scope"], "expected_generation": idle["generation"],
                "expected_revision": status["revision"], "camera": ENTITIES[0],
                "target": {"id": "development", "side": "client"}})
            self.assertTrue(play["success"])
            self.error(client.call("wayfarer.write", update), -32000, "conflict")
            client.result("scene.physics", {"op": "stop", "session_id": play["session_id"]})
            saved = client.result("wayfarer.write", update)
            self.error(client.call("wayfarer.write", update), -32000, "conflict")
            self.assertEqual(client.result("project.status")["revision"], status["revision"])
            client.result("project.close")
            client.result("project.open", project)
            self.error(client.call("wayfarer.write", {**create, "expected_revision": saved["revision"]}),
                       -32000, "conflict")
            reopened = client.result("wayfarer.read")
            self.assertEqual(reopened["catalog"], changed)
            external = path.read_bytes() + b"\n"
            path.write_bytes(external)
            self.error(client.call("wayfarer.write", {**create, "expected_revision": reopened["revision"]}),
                       -32000, "conflict")
            # Refresh the game file alone. The retained project must still match its source.
            current = client.result("wayfarer.read")["revision"]
            source = self.project / project["path"]
            original = source.read_bytes()
            try:
                source.write_bytes(original + b"\n")
                self.error(client.call("wayfarer.write", {**create, "expected_revision": current}),
                           -32000, "conflict")
            finally:
                source.write_bytes(original)
            self.assertEqual(path.read_bytes(), external)
            # Keep a valid source readable when a referenced NPC disappears.
            orphan = {**catalog, "quests": [{**quest, "target": SCENE}]}
            path.write_bytes(encoded(orphan))
            draft = client.result("wayfarer.read")
            self.assertEqual(draft["catalog"], orphan)
            self.error(client.call("wayfarer.write", {"catalog": orphan,
                       "expected_revision": draft["revision"]}), -32602)
            client.result("wayfarer.write", {**create, "expected_revision": draft["revision"]})
            self.assertEqual(json.loads(path.read_bytes(), object_pairs_hook=unique), catalog)
            duplicate = b'{"format":"shark.wayfarer",' + encoded(catalog)[1:]
            path.write_bytes(duplicate)
            self.error(client.call("wayfarer.read"), -32000)
            self.assertEqual(path.read_bytes(), duplicate)
            client.finish()

    def test_wayfarer_rejects_unsaved_scene_and_protected_paths(self):
        path = self.project / "Wayfarer.sharkgame"
        with self.client(opened=True) as client:
            catalog = client.result("wayfarer.read")["catalog"]
            create = {"catalog": catalog, "expected_revision": None}
            state = client.result("scene.mutation_status")
            client.result("scene.mutate", {"mutation_id": state["next"], "expected_revision": state["revision"],
                          "operation": {"type": "command", "command": {
                              "type": "set_name", "entity_id": ENTITIES[1], "name": "Unsaved"}}})
            self.assertTrue(client.result("project.status")["dirty"])
            self.error(client.call("wayfarer.write", create), -32000, "conflict")
            self.assertFalse(path.exists())
            client.finish()
        # An unopened scene still owns its declared source path, even with a case alias.
        project = json.loads(self.original["FeatureWorld.sharkproject"])
        project["scenes"].append({"scene_id": "71000000-0000-4000-8000-000000000003",
                                  "path": path.name.lower()})
        (self.project / "Other.sharkproject").write_bytes(encoded(project))
        with self.client() as client:
            client.result("project.open", {"path": "Other.sharkproject"})
            self.error(client.call("wayfarer.write", create), -32000, "conflict")
            self.assertFalse(path.exists())
            client.finish()

    def test_wayfarer_example_reopens_its_own_catalog(self):
        output = self.root / "Wayfarer"
        result = run_process([sys.executable, "-B", str(ROOT / "examples/wayfarer.py"),
                              "--author", str(ARGS.author), "--output", str(output)],
                             cwd=self.root, timeout=40)
        self.assertEqual(result.returncode, 0, result)
        self.assertFalse(result.timed_out or result.cleanup_errors or result.stderr, result)
        report = json.loads(result.stdout, object_pairs_hook=unique)
        saved = json.loads((output / "Wayfarer.sharkgame").read_bytes(), object_pairs_hook=unique)
        self.assertEqual(report["catalog"], saved)
        for source in ("Wayfarer.sharkproject", "scenes/SnowPass.sharkscene", "Wayfarer.sharkgame"):
            self.assertEqual(json.loads((output / source).read_bytes(), object_pairs_hook=unique),
                             json.loads((ROOT / "assets/Wayfarer" / source).read_bytes(), object_pairs_hook=unique))
        self.assertEqual({item["slot"] for item in saved["items"]}, {"none", "weapon", "armor"})
        quest, = saved["quests"]
        scene = json.loads((output / "scenes/SnowPass.sharkscene").read_bytes(), object_pairs_hook=unique)
        self.assertEqual(saved["scene_id"], scene["scene_id"])
        names = {e["entity_id"]: e["components"]["shark.name"]["value"] for e in scene["entities"]}
        self.assertEqual((names[quest["giver"]], names[quest["target"]]), ("Warden Mira", "Frost wolf"))
        self.assertEqual((quest["reward_item"], quest["reward_count"]), (saved["items"][0]["id"], 2))

    def test_cell_prepare_export_and_independent_owned_binary_inspection(self):
        # Separate static source; FeatureWorld intentionally retains its camera.
        root = self.root / "cell"
        root.mkdir()
        world = "20000000-0000-4000-8000-000000000002"
        project = {"format": "shark.project", "schema_version": 1,
                   "project_id": PROJECT, "world_id": world, "name": "Cell",
                   "startup_scene": SCENE,
                   "scenes": [{"scene_id": SCENE, "path": "Cell.sharkscene"}], "extras": {}}
        scene = {"format": "shark.scene", "schema_version": 1,
                 "project_id": PROJECT, "scene_id": SCENE,
                 "world_origin": {"world_id": world, "cell": [1000000000, 0, 0],
                                  "offset": [0, 0, 0]},
                 "entities": [{"entity_id": ENTITIES[0], "parent": None,
                               "components": {
                                   "shark.name": {"schema_version": 1, "value": "Ground"},
                                   "shark.transform": {"schema_version": 1,
                                                       "translation": [2, 0, 2],
                                                       "rotation": [0, 0, 0, 1],
                                                       "scale": [4, 4, 4]},
                                   "shark.mesh_renderer": {"schema_version": 1,
                                                           "asset_id": "00000000-0000-4000-8000-000000000014",
                                                           "mesh_index": 0, "visible": False}},
                               "extras": {"private_source": True}}], "extras": {}}
        originals = {"Cell.sharkproject": encoded(project), "Cell.sharkscene": encoded(scene)}
        for name, contents in originals.items():
            (root / name).write_bytes(contents)
        with PipeClient(self.root, root, "Cell.sharkproject") as client:
            before = client.result("project.status")
            parameters = {"expected_revision": before["revision"],
                          "expected_catalog": client.result("asset.catalog.status")["revision"],
                          "expected_cache": client.result("asset.cache.status")["revision"],
                          "world_id": world, "cell": {"x": 1000000000, "y": 0, "z": 0},
                          "content_revision": "17", "target": {"id": "local-server", "side": "server"},
                          "collision_entities": [ENTITIES[0]], "navigation_entities": [ENTITIES[0]]}
            prepared = client.result("scene.cell.prepare", parameters)
            self.assertFalse((root / "World.sharkcell").exists())
            self.assertNotIn("publication", prepared)
            export = dict(parameters, path="World.sharkcell", expected_digest="0" * 64)
            self.assertIn("error", client.call("scene.cell.export", export))
            self.assertFalse((root / "World.sharkcell").exists())
            export["expected_digest"] = prepared["payload_digest"]
            receipt = client.result("scene.cell.export", export)
            self.assertTrue(receipt["publication"]["published"])
            payload = (root / "World.sharkcell").read_bytes()
            self.assertEqual(hashlib.sha256(payload).hexdigest(), prepared["payload_digest"])
            self.assertEqual(payload[:8], b"SHKCELL1")
            self.assertEqual(struct.unpack_from("<I", payload, 8)[0], 2)
            self.assertEqual(payload[12:44], hashlib.sha256(payload[44:]).digest())
            scene_bytes = struct.unpack_from("<I", payload, 80)[0]
            cursor = 84 + scene_bytes
            self.assertEqual(struct.unpack_from("<I", payload, cursor)[0], 4)
            cursor += 4
            self.assertEqual(struct.unpack_from("<12d", payload, cursor),
                             (0, 0, 4, 4, 0, 4, 4, 0, 0, 0, 0, 0))
            cursor += 96
            for _ in range(2):
                self.assertEqual(struct.unpack_from("<I", payload, cursor)[0], 2)
                cursor += 4
                self.assertEqual(struct.unpack_from("<6I", payload, cursor), (0, 1, 2, 0, 2, 3))
                cursor += 24
            self.assertEqual(cursor, len(payload))
            self.assertNotIn(b"private_source", payload)
            observed = client.result("cell.inspect", {"path": "World.sharkcell"})
            self.assertEqual(observed["payload_digest"], prepared["payload_digest"])
            self.assertFalse(observed["mesh_closure_checked"])
            self.assertFalse(observed["runtime_assets_embedded"])
            self.assertNotIn("publication", observed)  # Current bytes are not an original receipt.
            self.assertIn("error", client.call("scene.cell.export", export))
            self.assertEqual(client.result("project.status"), before)
            client.finish()
        for name, contents in originals.items():
            self.assertEqual((root / name).read_bytes(), contents)

    def test_cli_failures_stay_off_protocol_stdout(self):
        for options in (["--stdio", "--request"],
                        ["--request", "--project", "FeatureWorld.sharkproject"],
                        ["--request", "--root", str(self.project), "--project", "missing.sharkproject"]):
            with self.subTest(options=options):
                process = subprocess.Popen([str(ARGS.author), *options], cwd=self.root,
                                           stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                                           stderr=subprocess.PIPE)
                try:
                    stdout, stderr = process.communicate(timeout=TIMEOUT)
                finally:
                    if process.poll() is None:
                        process.kill()
                        process.wait(timeout=1)
                self.assertEqual(process.returncode, 2, (stdout, stderr))
                self.assertEqual(stdout, b"")
                # stderr uses the same structured error envelope; Windows may
                # translate this diagnostic stream's final LF to CRLF.
                row = decode(stderr.replace(b"\r\n", b"\n"))
                self.assertIn("error", row)
                self.assertTrue(row["error"]["message"])

    def test_stdio_fragmented_unicode_notifications_and_clean_eof(self):
        with self.client() as client:
            notification = request("project.open", {"path": "FeatureWorld.sharkproject"})
            del notification["id"]
            client.send(encoded(notification) + b"\n")
            text = encoded(request("project.status", identity="caf\u00e9 \u96ea")) + b"\n"
            split = text.index(b"\xc3") + 1
            client.send(text[:split])
            client.send(text[split:])
            row = client.row()
            self.assertEqual(row["id"], "caf\u00e9 \u96ea")
            self.assertEqual(row["result"]["project_id"], PROJECT)
            self.assertTrue(row["result"]["open"])
            failed_notification = request("unimplemented.method")
            del failed_notification["id"]
            client.send(encoded(failed_notification) + b"\r\n" +
                        encoded(request("project.status", identity=None)) + b"\r\n")
            row = client.row()
            self.assertIsNone(row["id"])
            self.assertFalse(row["result"]["dirty"])
            self.assertEqual(row["result"]["pending_mutations"], 0)
            client.finish()

    def test_queries_projection_filter_pagination_and_revision_fences(self):
        with self.client(opened=True) as client:
            status = client.result("project.status")
            revision = status["revision"]
            self.assertTrue(all(isinstance(value, str) and value.isdecimal() for value in revision.values()))
            inspected = client.result("scene.inspect", {"entity_id": ENTITIES[2],
                "fields": ["name", "transform", "hierarchy"], "expected_revision": revision})
            self.assertEqual(inspected["revision"], revision)
            self.assertEqual(len(inspected["entities"]), 1)
            entity = inspected["entities"][0]
            self.assertEqual(entity["name"], "Waypoint \u96ea")
            # Core counts roots at depth one: Root -> Branch -> Waypoint.
            self.assertEqual(entity["hierarchy"], {"parent_id": ENTITIES[1], "child_count": 0, "depth": 3})
            self.assertEqual(entity["transform"]["local"]["translation"], [3, 0, 0])
            self.assertEqual(entity["transform"]["world_matrix"]["layout"], "column_major")
            self.assertEqual(entity["transform"]["world_matrix"]["values"][12:15], [15, 0, 0])
            roots = client.result("scene.query", {"selection": "roots", "name_prefix": "Root",
                "fields": ["name", "camera", "mesh_renderer"], "page_size": 4, "scan_budget": 4})
            self.assertTrue(roots["complete"])
            self.assertIsNone(roots["next_cursor"])
            rows = {entity["entity_id"]: entity for entity in roots["entities"]}
            self.assertEqual(set(rows), {ENTITIES[0], ENTITIES[3]})
            self.assertEqual(rows[ENTITIES[0]]["camera"]["projection"], "perspective")
            self.assertIsNone(rows[ENTITIES[0]]["mesh_renderer"])
            self.assertIsNone(rows[ENTITIES[3]]["camera"])
            self.assertEqual(rows[ENTITIES[3]]["mesh_renderer"], {
                "asset_id": "00000000-0000-4000-8000-000000000013", "mesh_index": 0, "visible": True})
            self.assertTrue(all("transform" not in item and "hierarchy" not in item for item in rows.values()))
            children = client.result("scene.query", {"selection": "children", "parent_id": ENTITIES[1],
                "name_prefix": "Waypoint \u96ea", "fields": []})
            self.assertEqual([value["entity_id"] for value in children["entities"]], [ENTITIES[2]])
            self.assertEqual(set(children["entities"][0]), {"entity_id", "scope", "authority"})
            page = client.result("scene.query", {"page_size": 1, "scan_budget": 1, "fields": [],
                "expected_revision": revision})
            first_cursor, found = page["next_cursor"], []
            for _ in range(5):
                self.assertEqual(page["revision"], revision)
                self.assertEqual(page["scope"], {"kind": "authored", "scene_id": SCENE})
                self.assertLessEqual(page["scanned_slots"], 1)
                found += [value["entity_id"] for value in page["entities"]]
                if page["complete"]:
                    self.assertIsNone(page["next_cursor"])
                    break
                self.assertIsInstance(page["next_cursor"], str)
                page = client.result("scene.continue", {"cursor": page["next_cursor"]})
            self.assertEqual(sorted(found), ENTITIES)
            self.error(client.call("scene.continue", {"cursor": first_cursor}), -32000, "conflict")
            stale = {**revision, "revision": str(int(revision["revision"]) + 1)}
            self.error(client.call("scene.query", {"expected_revision": stale}), -32000, "conflict")
            outstanding = [client.result("scene.query", {"page_size": 1, "fields": []})
                           for _ in range(32)]
            self.assertEqual(client.result("project.status")["cursors"], {"retained": 32, "maximum": 32})
            self.error(client.call("scene.query", {"page_size": 1}), -32000, "conflict")
            self.assertEqual(client.result("project.status")["cursors"]["retained"], 32)
            page = outstanding[0]
            for _ in range(4):
                if page["complete"]:
                    break
                page = client.result("scene.continue", {"cursor": page["next_cursor"]})
            self.assertTrue(page["complete"])
            self.assertEqual(client.result("project.status")["cursors"]["retained"], 31)
            self.assertIsInstance(client.result("scene.query", {"page_size": 1})["next_cursor"], str)
            self.assertEqual(client.result("project.status")["cursors"]["retained"], 32)
            self.assertEqual(client.result("project.close"), {"open": False})
            client.finish()

    def test_failed_open_preserves_owner_and_close_invalidates_cursors(self):
        with self.client() as client:
            self.assertEqual(client.result("project.status"), {"open": False})
            opened = client.result("project.open", {"path": "FeatureWorld.sharkproject"})
            cursor = client.result("scene.query", {"page_size": 1})["next_cursor"]
            for path in ("../escape.sharkproject", "missing.sharkproject"):
                self.assertIn("error", client.call("project.open", {"path": path}))
                self.assertEqual(client.result("project.status")["revision"], opened["revision"])
            self.assertEqual(client.result("project.close"), {"open": False})
            reopened = client.result("project.open", {"path": "FeatureWorld.sharkproject"})
            self.assertNotEqual(reopened["revision"]["scene_instance"], opened["revision"]["scene_instance"])
            self.error(client.call("scene.continue", {"cursor": cursor}), -32000, "conflict")
            self.error(client.call("scene.continue", {"cursor": "30000000-0000-4000-8000-000000000001"}),
                       -32000, "conflict")
            self.assertEqual(client.result("project.status")["project_id"], PROJECT)
            client.finish()

    def test_second_writer_exclusion_eof_and_process_death_release_lock(self):
        with self.client(opened=True) as client:
            self.assertTrue(client.result("project.status")["open"])
            competing = self.finite("--request", encoded(request("project.open", {
                "path": "FeatureWorld.sharkproject"})), expected=1)
            self.error(competing, -32000, "conflict")
            client.finish()
        with self.client(opened=True) as client:
            self.assertTrue(client.result("project.status")["open"])
            client.process.kill()
            self.assertNotEqual(client.process.wait(timeout=1), 0)
        reopened = self.finite("--request", encoded(request("project.open", {
            "path": "FeatureWorld.sharkproject"})))
        self.assertEqual(reopened["result"]["project_id"], PROJECT)
        command = [str(ARGS.author), "--request", "--root", str(self.project),
                   "--project", "FeatureWorld.sharkproject"]
        with tempfile.TemporaryFile() as stderr:
            with subprocess.Popen(command, cwd=self.root, stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, stderr=stderr) as process:
                try:
                    # Close the only stdout reader before asking the owned
                    # project for a response. EOF on stdin makes dispatch run.
                    process.stdout.close()
                    process.stdin.write(encoded(request("scene.query", {"fields": []})))
                    process.stdin.close()
                    self.assertEqual(process.wait(timeout=TIMEOUT), 2)
                finally:
                    if process.poll() is None:
                        process.kill()
                        process.wait(timeout=1)
            stderr.seek(0)
            self.assertEqual(stderr.read(RESPONSE_BYTES + 1), b"")
        reopened = self.finite("--request", encoded(request("project.status")), opened=True)
        self.assertEqual(reopened["result"]["project_id"], PROJECT)

    def test_bad_requests_do_not_dispatch_batches_or_corrupt_later_streams(self):
        with self.client() as client:
            bad = [
                (b'{"jsonrpc":"2.0","jsonrpc":"2.0"}', -32700),
                (b"\xff", -32700),
                (b"\0", -32700),
                (b"{", -32700),
                (encoded([request("project.open", {"path": "FeatureWorld.sharkproject"}),
                          request("project.status")]), -32600),
                (encoded({**request("project.status"), "protocol_version": 2}), -32001),
                (encoded({**request("project.status"), "id": True}), -32600),
                (encoded(request("future.capture")), -32601),
                (encoded(request("project.status", {"unexpected": True})), -32602),
            ]
            for body, expected in bad:
                with self.subTest(body=body[:100]):
                    client.send(body + b"\n")
                    row = client.row()
                    self.error(row, expected)
                    if expected == -32001:
                        self.assertEqual(row["error"]["data"]["supported_versions"], [1])
                    self.assertEqual(client.result("project.status"), {"open": False})
            client.finish()

    def test_request_boundary_is_body_bytes_and_oversize_does_not_drain_stdin(self):
        with self.client() as client:
            body = encoded(request("project.status"))
            writer, failures = client.send_large(body + b" " * (REQUEST_BYTES - len(body)) + b"\r\n")
            self.assertEqual(client.row()["result"], {"open": False})
            writer.join(timeout=1)
            self.assertFalse(writer.is_alive() or failures, failures)
            client.finish()
        with self.client() as client:
            writer, _ = client.send_large(b"x" * (REQUEST_BYTES + 1))
            # No LF or EOF has been sent: overlong frames must fail immediately.
            self.assertIn("error", client.row())
            self.assertEqual(client.process.wait(timeout=TIMEOUT), 2)
            writer.join(timeout=1)
            self.assertFalse(writer.is_alive())
            client.finish(expected=2)
        truncated = self.finite("--stdio", encoded(request("project.status")), expected=2)
        self.assertIn("error", truncated)
        oversized = self.finite("--request", b"x" * (REQUEST_BYTES + 1), expected=2)
        self.assertIn("error", oversized)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--author", type=Path, required=True)
    parser.add_argument("--project", type=Path, default=ROOT / "assets/FeatureWorld/FeatureWorld.sharkproject")
    ARGS, remaining = parser.parse_known_args()
    ARGS.author, ARGS.project = ARGS.author.resolve(), ARGS.project.resolve()
    unittest.main(argv=[sys.argv[0], *remaining])
