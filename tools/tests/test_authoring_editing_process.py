"""Terminal edits, retained outcomes, persistence and scoped text through real pipes."""
from __future__ import annotations

import argparse
import copy
import json
from pathlib import Path
import sys
import tempfile
import unittest

import test_authoring_protocol_process as pipes

ENTITY = "30000000-0000-4000-8000-000000000001"
CHILD = "30000000-0000-4000-8000-000000000002"
BATCH = "30000000-0000-4000-8000-000000000003"
ASSET = "30000000-0000-4000-8000-000000000004"
TRANSFORM = {"translation": [3, 4, 5], "rotation": [0, 0, 0, 1], "scale": [1, 1, 1]}
CAMERA = {"projection": "perspective", "vertical_fov_radians": 1.0,
          "orthographic_height": 10.0, "near_clip": 0.1, "far_clip": 100.0}
MESH = {"asset_id": ASSET, "mesh_index": 0, "visible": True}


class AuthoringEditingProcessTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="shark-terminal-edits-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        (self.root / "scenes").mkdir()
        (self.root / "scripts").mkdir()
        self.project_path = self.root / "FeatureWorld.sharkproject"
        self.scene_path = self.root / "scenes/FeatureWorld.sharkscene"
        for path in (self.project_path, self.scene_path):
            path.write_bytes((pipes.ARGS.project.parent / path.relative_to(self.root)).read_bytes())

    def client(self, opened=True):
        return pipes.PipeClient(self.root, self.root, "FeatureWorld.sharkproject" if opened else None)

    def mutation(self, client, operation, expected=None):
        state = client.result("scene.mutation_status")
        return {"mutation_id": state["next"], "expected_revision": expected or state["revision"],
                "operation": operation}

    def edit(self, client, command):
        intent = self.mutation(client, {"type": "command", "command": command})
        result = client.result("scene.mutate", intent)
        self.effect(result)
        return result

    def effect(self, result, *, ok=True):
        self.assertTrue(result["outcome"]["ok"], result)
        original = result["outcome"]["value"]
        self.assertIs(original["result"]["ok"], ok, result)
        return original["result"].get("value")

    def rpc_error(self, result, code=None):
        self.assertIn("error", result, result)
        if code is not None:
            self.assertEqual(result["error"]["data"]["code"], code, result)

    def inspect(self, client, entity=ENTITY):
        return client.result("scene.inspect", {"entity_id": entity,
                             "fields": ["name", "transform", "hierarchy", "camera", "mesh_renderer"]})["entities"][0]

    def save(self, client):
        revision = client.result("project.status")["revision"]
        saved = client.result("scene.save", {"expected_revision": revision})
        self.assertTrue(saved["success"] and saved["current_scene_clean"], saved)
        self.assertEqual(saved["saved_revision"], revision)
        self.assertTrue(saved["publication"]["published"])
        self.assertIn(saved["publication"]["durability"],
                      {"file_flushed", "file_and_directory_flushed", "directory_flush_failed"})
        return saved

    def test_preview_edit_history_save_and_reopen(self):
        with self.client() as client:
            base = client.result("project.status")
            original_bytes = self.scene_path.read_bytes()
            batch = {"id": BATCH, "commands": [
                {"type": "create_entity", "entity_id": ENTITY, "name": "Terminal camera",
                 "transform": TRANSFORM, "camera": CAMERA, "mesh_renderer": MESH},
                {"type": "create_entity", "entity_id": CHILD, "name": "Child", "parent_id": ENTITY}]}
            preview = client.result("scene.preview", {"batch": batch, "expected_revision": base["revision"]})
            self.assertTrue(preview["outcome"]["ok"])
            self.assertTrue(preview["outcome"]["value"]["changed"])
            self.assertEqual(preview["observed_revision"], base["revision"])
            self.assertEqual(client.result("project.status"), base)
            self.assertEqual(self.scene_path.read_bytes(), original_bytes)
            intent = self.mutation(client, {"type": "batch", "batch": batch})
            committed = client.result("scene.mutate", intent)
            self.assertEqual(set(self.effect(committed)["affected_entities"]), {ENTITY, CHILD})
            self.assertEqual(int(committed["observed_revision"]["revision"]),
                             int(base["revision"]["revision"]) + 1)
            row = self.inspect(client)
            self.assertEqual(row["name"], "Terminal camera")
            self.assertEqual(row["transform"]["local"], TRANSFORM)
            self.assertEqual(row["camera"], CAMERA)
            self.assertEqual(row["mesh_renderer"], MESH)
            self.assertEqual(self.inspect(client, CHILD)["hierarchy"]["parent_id"], ENTITY)
            self.rpc_error(client.call("project.close"), "conflict")
            self.edit(client, {"type": "set_name", "entity_id": ENTITY, "name": "Harbor \u96ea"})
            self.edit(client, {"type": "set_transform", "entity_id": ENTITY,
                               "transform": {**TRANSFORM, "translation": [7, 8, 9]}})
            self.edit(client, {"type": "reparent_entity", "entity_id": CHILD,
                               "parent_id": None, "mode": "keep_world"})
            self.assertEqual(self.inspect(client, CHILD)["transform"]["local"]["translation"], [7, 8, 9])
            self.edit(client, {"type": "set_camera", "entity_id": ENTITY, "camera": None})
            self.edit(client, {"type": "set_mesh_renderer", "entity_id": ENTITY, "mesh_renderer": None})
            self.assertIsNone(self.inspect(client)["camera"])
            self.assertIsNone(self.inspect(client)["mesh_renderer"])
            history = client.result("scene.history")
            self.save(client)
            self.assertEqual(client.result("scene.history"), history)
            undo = self.mutation(client, {"type": "undo", "ticket": history["next_undo"]["ticket"]})
            self.effect(client.result("scene.mutate", undo))
            self.assertEqual(self.inspect(client)["mesh_renderer"], MESH)
            history = client.result("scene.history")
            redo = self.mutation(client, {"type": "redo", "ticket": history["next_redo"]["ticket"]})
            self.effect(client.result("scene.mutate", redo))
            self.assertIsNone(self.inspect(client)["mesh_renderer"])
            self.edit(client, {"type": "delete_entity", "entity_id": CHILD})
            clear = self.mutation(client, {"type": "clear_history"})
            cleared = client.result("scene.mutate", clear)
            self.effect(cleared)
            self.assertEqual(cleared["outcome"]["value"]["history_after"]["undo_entries"], 0)
            self.save(client)
            old_revision = client.result("project.status")["revision"]
            client.result("project.close")
            opened = client.result("project.open", {"path": "FeatureWorld.sharkproject"})
            self.assertNotEqual(opened["revision"]["scene_instance"], old_revision["scene_instance"])
            self.assertEqual(self.inspect(client)["name"], "Harbor \u96ea")
            self.rpc_error(client.call("scene.inspect", {"entity_id": CHILD}))
            client.finish()
        saved = json.loads(self.scene_path.read_text(encoding="utf-8"))
        self.assertIn("Harbor \u96ea", json.dumps(saved, ensure_ascii=False))

    def test_audio_components_round_trip_and_exact_retained_retry(self):
        source = {"clip": ASSET, "volume": 0.5, "looping": True, "spatial": True,
                  "min_distance": 2.0, "max_distance": 30.0, "enabled": True, "play_on_start": True}
        with self.client() as client:
            self.edit(client, {"type": "create_entity", "entity_id": ENTITY,
                               "audio_listener": {}, "audio_source": {"clip": ASSET}})
            def inspect():
                return client.result("scene.inspect", {"entity_id": ENTITY,
                    "fields": ["audio_listener", "audio_source"]})["entities"][0]
            self.assertEqual(inspect()["audio_listener"], {"enabled": True})
            self.assertFalse(inspect()["audio_source"]["play_on_start"])
            command = {"type": "set_audio_source", "entity_id": ENTITY, "audio_source": source}
            intent = self.mutation(client, {"type": "command", "command": command})
            self.effect(client.result("scene.mutate", intent))
            self.assertEqual(client.result("scene.mutate", intent)["state"], "replayed")
            changed = copy.deepcopy(intent)
            changed["operation"]["command"]["audio_source"]["max_distance"] = 31.0
            self.assertEqual(client.result("scene.mutate", changed)["state"], "payload_mismatch")
            self.edit(client, {"type": "set_audio_listener", "entity_id": ENTITY,
                               "audio_listener": {"enabled": False}})
            self.save(client)
            client.result("project.close")
            client.result("project.open", {"path": "FeatureWorld.sharkproject"})
            self.assertEqual(inspect()["audio_source"], source)
            self.assertEqual(inspect()["audio_listener"], {"enabled": False})
            self.edit(client, {**command, "audio_source": None})
            self.assertIsNone(inspect()["audio_source"])
            client.finish()

    def test_script_discovery_retained_edits_and_reopen(self):
        first = {"source": "scripts/demo.lua", "enabled": True}
        second = {"source": "scripts/other.lua", "enabled": False}
        with self.client() as client:
            discovery = client.result("protocol.discover")
            self.assertIn("shark.script", json.dumps(discovery))
            self.assertIn("set_script", json.dumps(discovery))
            created = client.result("text.write", {"path": first["source"], "text": "return 1\n",
                                                    "expected_revision": None})
            self.assertTrue(created["publication"]["published"])
            self.edit(client, {"type": "create_entity", "entity_id": ENTITY,
                               "script": {"source": first["source"]}})
            def inspect(fields=("name", "transform", "hierarchy", "camera", "mesh_renderer", "rigid_body", "script")):
                return client.result("scene.inspect", {"entity_id": ENTITY, "fields": list(fields)})["entities"][0]
            self.assertEqual(inspect()["script"], first)
            self.assertNotIn("script", inspect(("name",)))
            before = client.result("project.status")
            bad = {"type": "set_script", "entity_id": ENTITY,
                   "script": {"source": "scripts/../escape.lua", "enabled": True}}
            self.effect(client.result("scene.mutate", self.mutation(client, {"type": "command", "command": bad})), ok=False)
            self.assertEqual(client.result("project.status"), before)
            malformed = {"type": "set_script", "entity_id": ENTITY,
                         "script": {"source": first["source"], "enabled": "yes"}}
            self.rpc_error(client.call("scene.mutate", self.mutation(client, {"type": "command", "command": malformed})))
            command = {"type": "set_script", "entity_id": ENTITY, "script": second}
            intent = self.mutation(client, {"type": "command", "command": command})
            result = client.result("scene.mutate", intent)
            self.effect(result)
            replay = client.result("scene.mutate", intent)
            self.assertEqual(replay["state"], "replayed")
            self.assertEqual(replay["outcome"], result["outcome"])
            for field, value in (("source", first["source"]), ("enabled", True)):
                mismatch = copy.deepcopy(intent)
                mismatch["operation"]["command"]["script"][field] = value
                self.assertEqual(client.result("scene.mutate", mismatch)["state"], "payload_mismatch")
            history = client.result("scene.history")
            self.effect(client.result("scene.mutate", self.mutation(client, {"type": "undo", "ticket": history["next_undo"]["ticket"]})))
            self.assertEqual(inspect()["script"], first)
            history = client.result("scene.history")
            self.effect(client.result("scene.mutate", self.mutation(client, {"type": "redo", "ticket": history["next_redo"]["ticket"]})))
            self.assertEqual(inspect()["script"], second)
            self.save(client)
            client.result("project.close")
            client.result("project.open", {"path": "FeatureWorld.sharkproject"})
            self.assertEqual(inspect()["script"], second)
            self.assertEqual(client.result("text.read", {"path": first["source"]})["text"], "return 1\n")
            client.finish()
        saved = json.loads(self.scene_path.read_text(encoding="utf-8"))
        component = next(row for row in saved["entities"] if row["entity_id"] == ENTITY)["components"]["shark.script"]
        self.assertEqual(component, {"schema_version": 1, **second})

    def test_rigid_body_discovery_retained_fields_constraints_and_reopen(self):
        body = {"motion": "dynamic", "shape": "capsule", "half_extents": [0.5, 0.75, 1.0],
                "radius": 0.25, "half_height": 0.75, "mass": 2.0, "friction": 0.5, "restitution": 0.25,
                "collision_layer": 3, "collision_mask": 18, "is_trigger": True}
        with self.client() as client:
            discovery = client.result("protocol.discover")
            self.assertIn("shark.rigid_body", json.dumps(discovery))
            self.edit(client, {"type": "create_entity", "entity_id": ENTITY,
                               "transform": TRANSFORM, "rigid_body": body})
            def inspect():
                return client.result("scene.inspect", {"entity_id": ENTITY,
                    "fields": ["name", "transform", "hierarchy", "camera", "mesh_renderer", "rigid_body"]})["entities"][0]
            self.assertEqual(inspect()["rigid_body"], body)
            before = client.result("project.status")
            bad = {"type": "set_transform", "entity_id": ENTITY,
                   "transform": {**TRANSFORM, "scale": [1, 2, 1]}}
            rejected = client.result("scene.mutate", self.mutation(client, {"type": "command", "command": bad}))
            self.effect(rejected, ok=False)
            self.assertEqual(client.result("project.status"), before)
            command = {"type": "set_rigid_body", "entity_id": ENTITY, "rigid_body": {**body, "mass": 4.0}}
            intent = self.mutation(client, {"type": "command", "command": command})
            first = client.result("scene.mutate", intent)
            self.effect(first)
            replay = client.result("scene.mutate", intent)
            self.assertEqual(replay["state"], "replayed")
            self.assertEqual(replay["outcome"], first["outcome"])
            for field in ("radius", "half_height", "mass", "friction", "restitution", "half_extents", "motion", "shape", "collision_layer", "collision_mask", "is_trigger"):
                mismatch = copy.deepcopy(intent)
                value = mismatch["operation"]["command"]["rigid_body"]
                if field == "half_extents": value[field][0] += 0.25
                elif field == "motion": value[field] = "static"
                elif field == "shape": value[field] = "sphere"
                elif field == "is_trigger": value[field] = False
                elif field in ("collision_layer", "collision_mask"): value[field] += 1
                else: value[field] += 0.125
                decision = client.result("scene.mutate", mismatch)
                self.assertEqual(decision["state"], "payload_mismatch")
            self.assertEqual(inspect()["rigid_body"], {**body, "mass": 4.0})
            history = client.result("scene.history")
            self.effect(client.result("scene.mutate", self.mutation(client, {"type": "undo", "ticket": history["next_undo"]["ticket"]})))
            self.assertEqual(inspect()["rigid_body"], body)
            history = client.result("scene.history")
            self.effect(client.result("scene.mutate", self.mutation(client, {"type": "redo", "ticket": history["next_redo"]["ticket"]})))
            self.save(client)
            client.result("project.close")
            client.result("project.open", {"path": "FeatureWorld.sharkproject"})
            self.assertEqual(inspect()["rigid_body"], {**body, "mass": 4.0})
            client.finish()
        saved = json.loads(self.scene_path.read_text(encoding="utf-8"))
        component = next(row for row in saved["entities"] if row["entity_id"] == ENTITY)["components"]["shark.rigid_body"]
        self.assertEqual(component, {"schema_version": 1, **body, "mass": 4.0})

    def test_physics_preview_frozen_source_contacts_retries_and_owner_lifetime(self):
        body = {"motion": "dynamic", "shape": "sphere", "half_extents": [0.5, 0.5, 0.5],
                "radius": 0.5, "half_height": 0.5, "mass": 2.0, "friction": 0.5,
                "restitution": 0.0, "collision_layer": 3, "collision_mask": 1 << 2,
                "is_trigger": False}
        sensor = {**body, "motion": "static", "shape": "box", "half_extents": [3, 3, 3],
                  "collision_layer": 2, "collision_mask": 1 << 3, "is_trigger": True}
        pose = {**TRANSFORM, "translation": [0, 2, 0]}
        with self.client() as client:
            discovery = client.result("protocol.discover")
            self.assertTrue(discovery["capabilities"]["physics_preview"])
            method = next(item for item in discovery["methods"] if item["name"] == "scene.physics")
            self.assertTrue(discovery["capabilities"]["play_hud"])
            self.assertIn("shark.hud.show", method["offline_play"]["hud"])
            self.assertIn("hud", method["result"]["properties"])
            self.assertTrue({"scripts", "runtime_revision", "teardown"} <= method["result"]["properties"].keys())
            script_path = "scripts/contact-preview.lua"
            client.result("text.write", {"path": script_path, "expected_revision": None,
                "text": """function on_contact_enter(other, self_trigger, other_trigger, tick)
    assert(not self_trigger and other_trigger and tick == 1)
    shark.log.info('contact:' .. other)
end
"""})
            self.edit(client, {"type": "create_entity", "entity_id": ENTITY, "name": "Preview ball",
                               "transform": pose, "rigid_body": body,
                               "script": {"source": script_path, "enabled": True}})
            self.edit(client, {"type": "create_entity", "entity_id": CHILD, "name": "Preview sensor",
                               "transform": {**pose, "translation": [0, 0, 0]}, "rigid_body": sensor})
            self.save(client)
            saved_bytes = self.scene_path.read_bytes()
            # Preview includes unsaved settings without publishing them to the file.
            self.edit(client, {"type": "set_rigid_body", "entity_id": ENTITY,
                               "rigid_body": {**body, "mass": 3.0}})
            source = client.result("project.status")
            history = client.result("scene.history")
            mutations = client.result("scene.mutation_status")
            observed = client.result("scene.physics", {"op": "status"})
            self.assertFalse(observed["active"])
            start = {"op": "start", "owner_scope": observed["owner_scope"],
                     "expected_generation": observed["generation"],
                     "expected_revision": source["revision"], "camera": pipes.ENTITIES[0],
                     "target": {"id": "physics-process", "side": "client"}}
            started = client.result("scene.physics", start)
            self.assertTrue(started["success"])
            self.assertEqual(started["tick"], "0")
            self.assertEqual(client.result("scene.physics", start), started)
            session = started["session_id"]
            live = client.result("scene.physics", {"op": "status"})
            self.assertEqual((live["bodies"], live["scripts"]), (2, 1))
            self.assertEqual(live["runtime_revision"], started["runtime_revision"])
            self.assertNotEqual(live["runtime_revision"]["scene_instance"],
                                source["revision"]["scene_instance"])
            self.rpc_error(client.call("project.close", {"unsaved": "reject"}), "conflict")
            self.rpc_error(client.call("scene.cell.export", {}), "conflict")
            bodies_request = {"op": "query", "session_id": session, "expected_tick": "0",
                              "expected_sequence": "1", "bodies_only": True, "limit": 128}
            body_page = client.result("scene.physics", bodies_request)
            body_rows = {row["entity_id"]: row for row in body_page["entities"]}
            self.assertTrue(body_page["complete"])
            self.assertEqual(set(body_rows), {ENTITY, CHILD})
            self.assertEqual(body_rows[ENTITY]["physics_body"]["pose"], pose)
            self.assertEqual(body_rows[ENTITY]["physics_body"]["velocity"]["linear"], [0, 0, 0])
            self.assertIsNone(body_rows[CHILD]["physics_body"]["velocity"])
            self.assertEqual(body_rows[CHILD]["physics_body"]["collider_half_extents"], [3, 3, 3])
            filt = {"session_id": session, "expected_tick": "0", "expected_sequence": "1",
                    "layer": 3, "mask": 1 << 2, "include_triggers": True}
            ray = {"op": "raycast", **filt, "from": [-5, 2, 0], "to": [5, 2, 0]}
            hits = client.result("scene.physics", ray)["hits"]
            self.assertEqual(len(hits), 1)
            self.assertEqual((hits[0]["entity_id"], hits[0]["is_trigger"]), (CHILD, True))
            self.assertAlmostEqual(hits[0]["fraction"], 0.2, places=5)
            self.assertAlmostEqual(hits[0]["position"][0], -3, places=5)
            self.assertAlmostEqual(hits[0]["normal"][0], -1, places=5)
            sphere = {"op": "overlap_sphere", **filt, "center": [0, 0, 0], "radius": 0.5}
            box = {"op": "overlap_box", **filt, "center": [0, 0, 0],
                   "half_extents": [0.5, 0.5, 0.5]}
            self.assertEqual(client.result("scene.physics", sphere)["hits"],
                             [{"entity_id": CHILD, "is_trigger": True}])
            self.assertEqual(client.result("scene.physics", box)["hits"],
                             [{"entity_id": CHILD, "is_trigger": True}])
            self.assertEqual(client.result("scene.physics", {**ray, "include_triggers": False})["hits"], [])
            self.assertEqual(client.result("scene.physics", {**ray, "ignore_entity_id": CHILD})["hits"], [])
            self.rpc_error(client.call("scene.physics", {**ray, "layer": 16}), "invalid_argument")
            self.rpc_error(client.call("scene.physics", {**ray, "from": [1, 2]}), "invalid_argument")
            self.rpc_error(client.call("scene.physics", {**ray, "mask": True}), "invalid_argument")
            self.rpc_error(client.call("scene.physics", {**ray, "expected_sequence": "2"}), "conflict")
            self.rpc_error(client.call("scene.physics", {**bodies_request, "expected_tick": "1"}), "conflict")
            self.assertEqual(client.result("scene.physics", {"op": "status"})["next_sequence"], "1")
            pending_edit = self.mutation(client, {"type": "command", "command": {
                "type": "set_name", "entity_id": ENTITY, "name": "Must remain frozen"}})
            self.rpc_error(client.call("scene.mutate", pending_edit), "conflict")
            self.rpc_error(client.call("scene.reload", {"expected_revision": source["revision"],
                                                         "unsaved": "discard"}), "conflict")
            self.assertEqual(client.result("scene.mutation_status"), mutations)

            step = {"op": "step", "session_id": session, "sequence": "1",
                    "expected_tick": "0", "ticks": 8}
            # Ignore the first actual pipe response, then reconcile the same operation.
            client.send(pipes.encoded(pipes.request("scene.physics", step, "ignored-step")) + b"\n")
            ignored = client.row()["result"]
            stepped = client.result("scene.physics", step)
            self.assertEqual(stepped, ignored)
            self.assertTrue(stepped["success"], stepped)
            self.assertEqual(stepped["tick"], "8")
            self.assertEqual(stepped["next_sequence"], "2")
            enters = [event for event in stepped["events"] if event["phase"] == "enter"]
            self.assertEqual(len(enters), 1, stepped)
            self.assertEqual(enters[0]["cause"], "simulation")
            participants = {enters[0][key]["entity_id"]: enters[0][key]["is_trigger"]
                            for key in ("first", "second")}
            self.assertEqual(participants, {ENTITY: False, CHILD: True})
            self.assertEqual([row["message"] for row in stepped["script_logs"]],
                             ["contact:" + CHILD])
            self.rpc_error(client.call("scene.physics", {**step, "ticks": 7}), "conflict")
            self.assertEqual(client.result("scene.physics", {"op": "status"})["last_operation"], stepped)

            query = {"op": "query", "session_id": session, "expected_tick": "8", "limit": 1}
            runtime_rows = []
            while True:
                page = client.result("scene.physics", query)
                runtime_rows.extend(page["entities"])
                if page["complete"]:
                    self.assertIsNone(page["next_offset"])
                    break
                query["offset"] = page["next_offset"]
            runtime = {row["entity_id"]: row for row in runtime_rows}
            self.assertLess(runtime[ENTITY]["transform"]["local"]["translation"][1], 2)
            self.assertEqual(runtime[ENTITY]["rigid_body"], {**body, "mass": 3.0})
            self.assertEqual(self.inspect(client)["transform"]["local"], pose)
            self.rpc_error(client.call("scene.physics", {**query, "expected_tick": "0"}), "conflict")

            remove = {"op": "remove", "session_id": session, "sequence": "2",
                      "expected_tick": "8", "entity_id": ENTITY}
            removed = client.result("scene.physics", remove)
            self.assertTrue(removed["success"], removed)
            self.assertEqual(removed["tick"], "8")
            self.assertEqual(client.result("scene.physics", remove), removed)
            self.assertEqual(len(removed["events"]), 1, removed)
            self.assertEqual(removed["events"][0]["phase"], "exit")
            self.assertEqual(removed["events"][0]["cause"], "body_removed")
            self.assertEqual(removed["events"][0]["first"], enters[0]["first"])
            self.assertEqual(removed["events"][0]["second"], enters[0]["second"])
            self.rpc_error(client.call("scene.physics", {**bodies_request, "expected_tick": "8",
                                                           "expected_sequence": "2"}), "conflict")
            remaining = client.result("scene.physics", {**bodies_request, "expected_tick": "8",
                                                         "expected_sequence": "3"})
            self.assertEqual([row["entity_id"] for row in remaining["entities"]], [CHILD])
            self.rpc_error(client.call("scene.physics", step), "conflict")
            all_rows = client.result("scene.physics", {"op": "query", "session_id": session,
                                                       "expected_tick": "8"})["entities"]
            detached = next(row for row in all_rows if row["entity_id"] == ENTITY)
            self.assertIsNone(detached["rigid_body"])
            # Runtime removal, native stepping and contact delivery cannot write source/history/files.
            self.assertEqual(client.result("project.status"), source)
            self.assertEqual(client.result("scene.history"), history)
            self.assertEqual(client.result("scene.mutation_status"), mutations)
            self.assertEqual(self.scene_path.read_bytes(), saved_bytes)

            stop = {"op": "stop", "session_id": session}
            final = client.result("scene.physics", {"op": "status"})
            self.assertEqual(final["bodies"], 1)
            self.assertNotEqual(final["runtime_revision"], live["runtime_revision"])
            self.assertEqual(final["source_revision"], source["revision"])
            self.rpc_error(client.call("scene.physics", {**stop, "apply_back": True}), "invalid_argument")
            stopped = client.result("scene.physics", stop)
            self.assertTrue(stopped["success"])
            self.assertEqual(stopped["runtime_revision"], final["runtime_revision"])
            self.assertEqual(stopped["teardown"], {"scripts_closed": True, "physics_closed": True,
                                                   "scene_closed": True, "error": None})
            self.assertEqual(client.result("scene.physics", stop), stopped)
            self.assertEqual(client.result("scene.physics", start), started)
            observed = client.result("scene.physics", {"op": "status"})
            self.assertFalse(observed["active"])
            self.assertIsNone(observed["runtime_revision"])
            self.assertEqual((observed["bodies"], observed["scripts"], observed["entity_count"]), (0, 0, 0))
            restarted = client.result("scene.physics", {**start, "expected_generation": observed["generation"]})
            self.assertNotEqual(restarted["runtime_revision"]["scene_instance"],
                                started["runtime_revision"]["scene_instance"])
            fresh = client.result("scene.physics", {**bodies_request, "session_id": restarted["session_id"]})
            self.assertEqual([row["physics_body"] for row in fresh["entities"]],
                             [row["physics_body"] for row in body_page["entities"]])
            self.assertNotEqual(restarted["session_id"], session)
            self.assertEqual(restarted["tick"], "0")
            # An old stop cannot close a newer session.
            self.rpc_error(client.call("scene.physics", stop), "conflict")
            self.assertEqual(client.result("scene.physics", {"op": "status"})["session_id"], restarted["session_id"])
            self.rpc_error(client.call("scene.physics", remove), "conflict")
            repeated = client.result("scene.physics", {**step, "session_id": restarted["session_id"]})
            self.assertEqual(repeated["events"], stepped["events"])
            self.assertEqual(repeated["script_logs"], stepped["script_logs"])
            # Dirty close destroys the live preview before releasing the project writer.
            client.result("project.close", {"unsaved": "discard", "expected_revision": source["revision"]})
            client.result("project.open", {"path": "FeatureWorld.sharkproject"})
            reopened = client.result("scene.physics", {"op": "status"})
            self.assertFalse(reopened["active"])
            self.assertNotEqual(reopened["owner_scope"], start["owner_scope"])
            self.rpc_error(client.call("scene.physics", start), "conflict")
            self.assertEqual(self.scene_path.read_bytes(), saved_bytes)
            self.assertFalse(client.result("project.status")["dirty"])
            self.assertEqual(client.result("scene.history")["undo_entries"], 0)
            restored = client.result("scene.inspect", {"entity_id": ENTITY,
                "fields": ["rigid_body", "transform"]})["entities"][0]
            self.assertEqual(restored["rigid_body"], body)
            self.assertEqual(restored["transform"]["local"], pose)

            # A manual Save during play publishes only the current authored edit.
            self.edit(client, {"type": "set_name", "entity_id": ENTITY, "name": "Edited at rest"})
            replay = client.result("scene.physics", {**start, "owner_scope": reopened["owner_scope"],
                "expected_generation": reopened["generation"],
                "expected_revision": client.result("project.status")["revision"]})
            play_id = replay["session_id"]
            self.assertTrue(client.result("scene.physics", {**step, "session_id": play_id})["success"])
            self.assertTrue(client.result("scene.physics", {**remove, "session_id": play_id})["success"])
            live = client.result("scene.physics", {"op": "status"})
            self.rpc_error(client.call("scene.save", {"expected_revision": live["runtime_revision"]}), "conflict")
            self.assertEqual(self.scene_path.read_bytes(), saved_bytes)
            self.save(client)
            self.assertEqual(client.result("scene.physics", {"op": "status"}), live)
            client.result("scene.physics", {"op": "stop", "session_id": play_id})
            saved = json.loads(self.scene_path.read_bytes())
            actor = next(row["components"] for row in saved["entities"] if row["entity_id"] == ENTITY)
            self.assertEqual(actor["shark.name"]["value"], "Edited at rest")
            self.assertEqual(actor["shark.transform"]["translation"], pose["translation"])
            self.assertEqual(actor["shark.rigid_body"]["mass"], body["mass"])
            client.finish()

    def test_shared_offline_play_controls(self):
        steps = json.loads((pipes.ROOT / "tests/fixtures/play_controls.json").read_text(encoding="utf-8"))
        self.assertEqual(len(steps), 9)
        with self.client() as client:
            original = client.result("project.status")
            state = client.result("scene.physics", {"op": "status"})
            self.assertEqual(state["available_controls"], ["start"])
            for row in steps:
                op = row["op"]
                self.assertIn(op, state["available_controls"])
                params = {"op": op}
                if op == "start":
                    params.update(owner_scope=state["owner_scope"], expected_generation=state["generation"],
                                  expected_revision=original["revision"], camera=pipes.ENTITIES[0],
                                  target={"id": "play-controls", "side": "client"})
                else:
                    params["session_id"] = state["session_id"]
                    if op != "stop":
                        params.update(sequence=state["next_sequence"], expected_tick=state["tick"])
                if "ms" in row:
                    params["now_ns"] = str(row["ms"] * 1_000_000)
                if op == "poll":
                    params["blocked"] = row.get("blocked", False)
                receipt = client.result("scene.physics", params)
                self.assertTrue(receipt["completed"] and receipt["success"], receipt)
                self.assertEqual((receipt["op"], receipt["play_state"], receipt["tick"]),
                                 (op, row["state"], str(row["tick"])))
                self.assertEqual(receipt.get("executed", 0), row["executed"])
                state = client.result("scene.physics", {"op": "status"})
                self.assertEqual(state["play_state"], row["state"])
                self.assertEqual(state["next_sequence"], str(row["next"]))
                if op == "stop":
                    self.assertEqual(state["tick"], "0")
                    self.assertEqual(state["last_stop"], {k: receipt[k] for k in state["last_stop"]})
                    self.assertEqual(client.result("scene.physics", params), receipt)
                else:
                    self.assertEqual(state["tick"], receipt["tick"])
                    self.assertEqual(state["last_start" if op == "start" else "last_operation"], receipt)
            self.assertEqual(client.result("project.status"), original)
            client.finish()

    def test_play_clock_fences_retries_and_paused_time(self):
        with self.client() as client:
            path = "scripts/clock.lua"
            client.result("text.write", {"path": path, "expected_revision": None,
                                         "text": "function on_fixed_update() shark.log.info('tick:' .. shark.time.tick()) end"})
            self.edit(client, {"type": "create_entity", "entity_id": ENTITY, "name": "Clock",
                               "script": {"source": path, "enabled": True}})
            status = client.result("scene.physics", {"op": "status"})
            start = {"op": "start", "owner_scope": status["owner_scope"],
                     "expected_generation": status["generation"], "camera": pipes.ENTITIES[0],
                     "expected_revision": client.result("project.status")["revision"],
                     "target": {"id": "play-clock", "side": "client"}}
            self.rpc_error(client.call("scene.physics", {**start, "now_ns": str(2**63)}), "invalid_argument")
            started = client.result("scene.physics", start)
            self.assertFalse(started["timing"]["running"])
            self.assertEqual(started["action_names"], ["interact", "jump", "move.backward", "move.forward",
                                                       "move.left", "move.right", "primary", "restart"])
            session = started["session_id"]

            def command(op, previous, ms, **fields):
                return {"op": op, "session_id": session, "sequence": previous["next_sequence"],
                        "expected_tick": previous["tick"], "now_ns": str(ms * 1_000_000), **fields}

            resume = command("resume", started, 1000)
            running = client.result("scene.physics", resume)
            self.assertEqual(running["tick"], "0")
            self.assertTrue(running["timing"]["running"])
            self.assertEqual(client.result("scene.physics", resume), running)
            rejected = client.call("scene.physics", command("single_step", running, 9000))
            self.rpc_error(rejected, "conflict")
            self.assertFalse(rejected["error"]["data"]["outcome_may_have_changed"])
            poll = command("poll", running, 1020, blocked=False)
            self.rpc_error(client.call("scene.physics", {**poll, "blocked": 1}), "invalid_argument")
            self.rpc_error(client.call("scene.physics", {**poll, "now_ns": "01"}), "invalid_argument")
            client.send(pipes.encoded(pipes.request("scene.physics", poll, "ignored-poll")) + b"\n")
            original = client.row()["result"]
            advanced = client.result("scene.physics", poll)
            self.assertEqual(advanced, original)
            self.assertEqual([row["message"] for row in advanced["script_logs"]], ["tick:0"])
            self.assertEqual(advanced["timing"]["alpha"], 0.2)
            self.rpc_error(client.call("scene.physics", {**poll, "now_ns": "9000000000"}), "conflict")
            self.assertEqual(client.result("scene.physics", {"op": "status"})["last_operation"], advanced)

            paused = client.result("scene.physics", command("pause", advanced, 2000))
            frozen = client.result("scene.physics", command("poll", paused, 5000, blocked=False))
            self.assertEqual((frozen["tick"], frozen["script_logs"], frozen["timing"]["alpha"]), ("1", [], 1))
            single = command("single_step", frozen, 6000)
            stepped = client.result("scene.physics", single)
            self.assertEqual(client.result("scene.physics", single), stepped)
            self.assertEqual([row["message"] for row in stepped["script_logs"]], ["tick:1"])
            self.assertFalse(stepped["timing"]["running"])
            resumed = client.result("scene.physics", command("resume", stepped, 8000))
            regressed = client.result("scene.physics", command("poll", resumed, 7000, blocked=False))
            self.assertTrue(regressed["clamped_delta"])
            self.assertEqual(regressed["timing"]["now_ns"], "8000000000")
            fresh = client.result("scene.physics", command("poll", regressed, 8015, blocked=False))
            self.assertEqual(fresh["tick"], "2")
            self.assertEqual(fresh["timing"]["alpha"], 1)  # Hold the stepped pose until the next tick.
            final = client.result("scene.physics", command("poll", fresh, 8020, blocked=False))
            self.assertEqual(final["tick"], "3")
            self.assertEqual(final["timing"]["alpha"], 0.2)
            self.assertEqual([row["message"] for row in final["script_logs"]], ["tick:2"])
            client.result("scene.physics", {"op": "stop", "session_id": session})
            stopped = client.result("scene.physics", {"op": "status"})
            self.assertIsNone(stopped["timing"])
            self.assertEqual(stopped["last_operation"], final)
            client.finish()

    def test_play_input_replay_cancellation_and_fixed_tick_edges(self):
        with self.client() as client:
            path = "scripts/input.lua"
            client.result("text.write", {"path": path, "expected_revision": None, "text": """
function on_fixed_update()
    local a = shark.input.action('right')
    shark.hud.show(a.held and shark.time.tick() or nil, a.pressed, a.released, a.released)
    shark.log.info((a.held and 'held' or 'up') .. (a.pressed and ' press' or '')
        .. (a.repeated and ' repeat' or '') .. (a.released and ' release' or ''))
end
"""})
            self.edit(client, {"type": "set_script", "entity_id": pipes.ENTITIES[0],
                               "script": {"source": path, "enabled": True}})
            status = client.result("scene.physics", {"op": "status"})
            start = {"op": "start", "owner_scope": status["owner_scope"],
                     "expected_generation": status["generation"], "camera": pipes.ENTITIES[0],
                     "expected_revision": client.result("project.status")["revision"], "now_ns": "0",
                     "target": {"id": "play-input", "side": "client"}, "action_names": ["right", "left"]}
            for names in ([], ["right", "right"]):
                self.rpc_error(client.call("scene.physics", {**start, "action_names": names}))
            state = client.result("scene.physics", start)
            self.assertEqual(state["action_names"], ["left", "right"])
            self.assertEqual(client.result("scene.physics", {"op": "status"})["action_names"], ["left", "right"])
            session = state["session_id"]
            press = {"action": "right", "edge": "press"}
            release = {"action": "right", "edge": "release"}
            repeat = {"action": "right", "edge": "repeat"}

            def command(ms, op="poll", **fields):
                params = {"op": op, "session_id": session, "sequence": state["next_sequence"],
                          "expected_tick": state["tick"]}
                if ms is not None:
                    params["now_ns"] = str(ms * 1_000_000)
                if op == "poll":
                    params["blocked"] = False
                return {**params, **fields}

            def advance(params, *messages):
                nonlocal state
                first = int(state["tick"])
                state = client.result("scene.physics", params)
                self.assertTrue(state["success"], state)
                self.assertEqual((state["executed"], int(state["tick"])), (len(messages), first + len(messages)))
                self.assertEqual([(row["tick"], row["message"]) for row in state["script_logs"]],
                                 [(str(first + index), text) for index, text in enumerate(messages)])

            before = client.result("scene.physics", {"op": "status"})
            for fields, code in (({"input": [press, {"action": "unknown", "edge": "press"}]}, "invalid_id"),
                                 ({"input": [repeat]}, "invalid_argument"),
                                 ({"input": [press], "blocked": True}, None),
                                 ({"input": [press], "cancel_input": True}, None)):
                self.rpc_error(client.call("scene.physics", command(50, **fields)), code)
                self.assertEqual(client.result("scene.physics", {"op": "status"}), before)

            queued = command(5, input=[press])
            advance(queued)
            self.assertEqual(state["hud"], {"score": None, "paused": False, "game_over": False, "restart": False})
            self.assertEqual(client.result("scene.physics", queued), state)
            self.rpc_error(client.call("scene.physics", {**queued, "input": [release]}), "conflict")
            advance(command(10, input=[release]))
            advance(command(50), "up press release", "up", "up")
            advance(command(70, input=[press]), "held press")
            self.assertEqual(state["hud"], {"score": 3, "paused": True, "game_over": False, "restart": False})
            self.assertEqual(state["play_state"], "running")
            advance(command(75, input=[repeat]))
            advance(command(80, cancel_input=True))
            advance(command(85), "up release")
            self.assertEqual(state["hud"], {"score": None, "paused": False, "game_over": True, "restart": True})
            self.assertEqual(client.result("scene.physics", {"op": "status"})["hud"], state["hud"])
            advance(command(90, input=[press]))
            advance(command(95, cancel_input=True))
            advance(command(100), "up")
            advance(command(120, input=[{"action": "right", "edge": "hold"}]), "held")
            advance(command(125, blocked=True))
            advance(command(130))
            advance(command(150), "up release")
            advance(command(170, input=[press]), "held press")
            advance(command(175, "pause"))
            self.rpc_error(client.call("scene.physics", command(200, input=[press])))
            advance(command(225, "single_step"), "up release")
            advance(command(250, "single_step", input=[press]), "held press")
            batch = command(None, "step", ticks=2, input=[repeat])
            advance(batch, "held repeat", "held")
            self.assertEqual(client.result("scene.physics", batch), state)
            advance(command(None, "step", ticks=1, input=[release]), "up release")
            client.result("scene.physics", {"op": "stop", "session_id": session})
            client.finish()

    def test_physics_query_overflow_has_no_partial_result(self):
        body = {"motion": "static", "shape": "sphere", "half_extents": [0.5, 0.5, 0.5],
                "radius": 0.5, "half_height": 0.5, "mass": 1.0, "friction": 0.5,
                "restitution": 0.0, "collision_layer": 0, "collision_mask": 65535,
                "is_trigger": False}
        with self.client() as client:
            for entity, x in ((ENTITY, 0), (CHILD, 2)):
                self.edit(client, {"type": "create_entity", "entity_id": entity, "name": "Target",
                                   "transform": {**TRANSFORM, "translation": [x, 0, 0]},
                                   "rigid_body": body})
            source = client.result("project.status")
            history = client.result("scene.history")
            status = client.result("scene.physics", {"op": "status"})
            started = client.result("scene.physics", {"op": "start", "owner_scope": status["owner_scope"],
                "expected_generation": status["generation"], "expected_revision": source["revision"],
                "camera": pipes.ENTITIES[0], "target": {"id": "query-overflow", "side": "client"}})
            request = {"op": "raycast", "session_id": started["session_id"], "expected_tick": "0",
                       "expected_sequence": "1", "from": [-3, 0, 0], "to": [5, 0, 0],
                       "layer": 0, "mask": 65535, "include_triggers": True, "max_hits": 1}
            self.rpc_error(client.call("scene.physics", request), "conflict")
            result = client.result("scene.physics", {**request, "max_hits": 2})
            self.assertEqual([hit["entity_id"] for hit in result["hits"]], [ENTITY, CHILD])
            self.assertAlmostEqual(result["hits"][0]["fraction"], 2.5 / 8, places=5)
            self.assertAlmostEqual(result["hits"][1]["fraction"], 4.5 / 8, places=5)
            self.assertEqual(client.result("project.status"), source)
            self.assertEqual(client.result("scene.history"), history)
            self.assertEqual(client.result("scene.physics", {"op": "status"})["next_sequence"], "1")
            client.result("scene.physics", {"op": "stop", "session_id": started["session_id"]})
            client.finish()

    def test_script_preview_lifecycle_replay_and_source_isolation(self):
        path = "scripts/preview.lua"
        first_source = """shark.log.info('loaded')
function on_init() shark.log.info('init:' .. shark.entity.name()) end
function on_update() shark.log.info('update') end
function on_fixed_update() shark.log.info('fixed:' .. shark.time.tick()) end
function on_destroy() shark.log.info('destroy') end
"""
        replacement_source = "function on_init() shark.log.info('replacement') end\n"
        with self.client() as client:
            self.assertTrue(client.result("protocol.discover")["capabilities"]["script_preview"])
            created = client.result("text.write", {"path": path, "text": first_source,
                                                    "expected_revision": None})
            stale = client.result("text.read", {"path": path})["revision"]
            updated = client.result("text.write", {"path": path, "text": first_source + "-- first\n",
                                                    "expected_revision": created["revision"]})
            self.rpc_error(client.call("text.write", {"path": path, "text": "stale",
                                                       "expected_revision": stale}), "conflict")
            self.edit(client, {"type": "create_entity", "entity_id": ENTITY, "name": "Script actor",
                               "script": {"source": path, "enabled": True}})
            self.save(client)
            saved_bytes = self.scene_path.read_bytes()
            self.edit(client, {"type": "set_name", "entity_id": ENTITY, "name": "Unsaved actor"})
            source = client.result("project.status")
            self.assertTrue(source["dirty"])
            history = client.result("scene.history")
            mutations = client.result("scene.mutation_status")
            observed = client.result("scene.physics", {"op": "status"})
            start = {"op": "start", "owner_scope": observed["owner_scope"],
                     "expected_generation": observed["generation"],
                     "expected_revision": source["revision"], "camera": pipes.ENTITIES[0],
                     "target": {"id": "script-process", "side": "client"}}
            started = client.result("scene.physics", start)
            self.assertTrue(started["success"], started)
            self.assertEqual(client.result("scene.physics", start), started)
            self.assertEqual([(row["entity_id"], row["phase"], row["message"])
                              for row in started["script_logs"]],
                             [(ENTITY, "load", "loaded"), (ENTITY, "init", "init:Unsaved actor")])
            session = started["session_id"]
            # Active play blocks source publication without consuming the token.
            self.rpc_error(client.call("text.write", {"path": path, "text": replacement_source,
                                                       "expected_revision": updated["revision"]}), "conflict")
            step = {"op": "step", "session_id": session, "sequence": "1",
                    "expected_tick": "0", "ticks": 2}
            stepped = client.result("scene.physics", step)
            self.assertTrue(stepped["success"], stepped)
            self.assertEqual(stepped["tick"], "2")
            self.assertEqual([(row["phase"], row["message"]) for row in stepped["script_logs"]],
                             [("update", "update"), ("fixed_update", "fixed:0"),
                              ("update", "update"), ("fixed_update", "fixed:1")])
            self.assertEqual(client.result("scene.physics", step), stepped)
            self.assertEqual(client.result("scene.physics", {"op": "status"})["last_operation"], stepped)
            stop = {"op": "stop", "session_id": session}
            stopped = client.result("scene.physics", stop)
            self.assertEqual([row["message"] for row in stopped["script_logs"]], ["destroy"])
            self.assertEqual(stopped["script_errors"], [])
            self.assertEqual(stopped["script_discarded"], 0)
            self.assertEqual(client.result("scene.physics", stop), stopped)
            self.assertEqual(client.result("project.status"), source)
            self.assertEqual(client.result("scene.history"), history)
            self.assertEqual(client.result("scene.mutation_status"), mutations)
            self.assertEqual(self.scene_path.read_bytes(), saved_bytes)
            client.result("text.write", {"path": path, "text": replacement_source,
                                         "expected_revision": updated["revision"]})
            observed = client.result("scene.physics", {"op": "status"})
            restarted = client.result("scene.physics", {**start, "expected_generation": observed["generation"]})
            self.assertEqual([row["message"] for row in restarted["script_logs"]], ["replacement"])
            client.result("scene.physics", {"op": "stop", "session_id": restarted["session_id"]})
            client.result("project.close", {"unsaved": "discard", "expected_revision": source["revision"]})
            client.result("project.open", {"path": "FeatureWorld.sharkproject"})
            self.assertEqual(self.inspect(client)["name"], "Script actor")
            self.assertEqual(client.result("text.read", {"path": path})["text"], replacement_source)
            client.finish()

    def test_script_preview_diagnostics_runaway_and_recovery(self):
        path = "scripts/fault.lua"
        with self.client() as client:
            token = client.result("text.write", {"path": path, "text": "function on_init(\n",
                                                  "expected_revision": None})["revision"]
            self.edit(client, {"type": "create_entity", "entity_id": ENTITY, "name": "Fault actor",
                               "script": {"source": path, "enabled": True}})
            self.edit(client, {"type": "create_entity", "entity_id": CHILD, "name": "Fault child",
                               "script": {"source": path, "enabled": True}})
            self.save(client)
            source = client.result("project.status")
            saved_bytes = self.scene_path.read_bytes()
            history = client.result("scene.history")

            def start_request():
                observed = client.result("scene.physics", {"op": "status"})
                return {"op": "start", "owner_scope": observed["owner_scope"],
                        "expected_generation": observed["generation"],
                        "expected_revision": source["revision"], "camera": pipes.ENTITIES[0],
                        "target": {"id": "script-failure", "side": "client"}}

            before = client.result("scene.physics", {"op": "status"})
            failed = client.call("scene.physics", start_request())
            self.rpc_error(failed)
            context = failed["error"]["data"]["context"]
            self.assertEqual((context["path"], context["entity_id"]), (path, ENTITY))
            self.assertFalse(client.result("scene.physics", {"op": "status"})["active"])
            partial_init = ("function on_init() if shark.entity.name() == 'Fault child' then "
                            "error('init failure') end end\n"
                            "function on_destroy() shark.log.info('destroy') end\n")
            token = client.result("text.write", {"path": path, "text": partial_init,
                                                 "expected_revision": token})["revision"]
            failed = client.call("scene.physics", start_request())
            self.rpc_error(failed)
            context = failed["error"]["data"]["context"]
            self.assertEqual((context["path"], context["entity_id"]), (path, CHILD))
            self.assertEqual(client.result("scene.physics", {"op": "status"}), before)
            # The next start must acquire ownership even after earlier init succeeded.
            for program in ("function on_fixed_update() error('script failure') end\n",
                            "function on_fixed_update() while true do end end\n"):
                token = client.result("text.write", {"path": path, "text": program,
                                                     "expected_revision": token})["revision"]
                started = client.result("scene.physics", start_request())
                step = {"op": "step", "session_id": started["session_id"],
                        "sequence": "1", "expected_tick": "0", "ticks": 1}
                failed_step = client.result("scene.physics", step)
                self.assertFalse(failed_step["success"], failed_step)
                self.assertTrue(failed_step["faulted"], failed_step)
                context = failed_step["error"]["context"]
                self.assertEqual((context["path"], context["entity_id"]), (path, ENTITY))
                self.assertEqual(client.result("scene.physics", step), failed_step)
                self.assertEqual(client.result("scene.physics", {"op": "status"})["last_operation"], failed_step)
                client.result("scene.physics", {"op": "stop", "session_id": started["session_id"]})

            # One full tick completes before the operation-wide log queue fills.
            token = client.result("text.write", {"path": path,
                "text": "function on_fixed_update() shark.hud.show(shark.time.tick(), false, false, false) "
                        "for i=1,65 do shark.log.info('line') end end\n",
                "expected_revision": token})["revision"]
            started = client.result("scene.physics", start_request())
            step = {"op": "step", "session_id": started["session_id"],
                    "sequence": "1", "expected_tick": "0", "ticks": 2}
            overflow = client.result("scene.physics", step)
            self.assertFalse(overflow["success"], overflow)
            self.assertTrue(overflow["faulted"], overflow)
            self.assertTrue(overflow["completed"])
            fault = client.result("scene.physics", {"op": "status"})
            self.assertEqual(fault["play_state"], "faulted")
            self.assertEqual(fault["available_controls"], ["stop"])
            self.assertEqual(overflow["tick"], "1")
            self.assertEqual(overflow["executed"], 1)
            self.assertEqual(overflow["hud"]["score"], 0)  # Never publish the failed second tick.
            self.assertEqual(fault["hud"], overflow["hud"])
            self.assertIsNone(overflow["discarded"])
            self.assertIsNone(overflow["clamped_delta"])
            self.assertEqual(len(overflow["script_logs"]), 256)
            self.assertEqual(overflow["error"]["context"]["path"], path)
            self.assertEqual(client.result("scene.physics", step), overflow)
            client.result("scene.physics", {"op": "stop", "session_id": started["session_id"]})

            token = client.result("text.write", {"path": path,
                "text": """function on_fixed_update() shark.log.info('recovered') end
function on_destroy()
    shark.log.info(shark.entity.name())
    if shark.entity.name() == 'Fault child' then error('destroy failure') end
end
""",
                "expected_revision": token})["revision"]
            recovered = client.result("scene.physics", start_request())
            step = {"op": "step", "session_id": recovered["session_id"],
                    "sequence": "1", "expected_tick": "0", "ticks": 1}
            result = client.result("scene.physics", step)
            self.assertTrue(result["success"], result)
            self.assertEqual([row["message"] for row in result["script_logs"]], ["recovered", "recovered"])
            stop = {"op": "stop", "session_id": recovered["session_id"]}
            released = client.result("scene.physics", stop)
            self.assertTrue(released["success"])
            self.assertEqual([row["message"] for row in released["script_logs"]],
                             ["Fault child", "Fault actor"])
            self.assertEqual([row["context"]["entity_id"] for row in released["script_errors"]], [CHILD])
            self.assertEqual(client.result("scene.physics", {"op": "status"})["last_stop"]["script_error_count"], 1)
            self.assertEqual(released["script_discarded"], 0)
            self.assertEqual(client.result("scene.physics", stop), released)
            self.assertEqual(client.result("scene.physics", {"op": "status"})["scripts"], 0)
            self.assertEqual(client.result("project.status"), source)
            self.assertEqual(client.result("scene.history"), history)
            self.assertEqual(self.scene_path.read_bytes(), saved_bytes)
            client.finish()

    def test_retained_replay_mismatch_rejection_expiry_and_restart(self):
        original_bytes = self.scene_path.read_bytes()
        with self.client() as client:
            intent = self.mutation(client, {"type": "command", "command": {
                "type": "set_name", "entity_id": pipes.ENTITIES[0], "name": "Lost reply"}})
            client.send(pipes.encoded(pipes.request("scene.mutate", intent, "discard-me")) + b"\n")
            client.row()  # Delivery was intentionally ignored by this caller.
            replay = client.result("scene.mutate", intent)
            self.assertEqual(replay["state"], "replayed")
            self.assertTrue(self.effect(replay)["changed"])
            self.assertEqual(client.result("scene.history")["undo_entries"], 1)
            lookup = client.result("scene.mutation_outcome", {"mutation_id": intent["mutation_id"]})
            self.assertEqual(lookup["state"], "retained")
            self.assertEqual(lookup["outcome"], replay["outcome"])
            different = copy.deepcopy(intent)
            different["operation"]["command"]["name"] = "Wrong replacement"
            mismatch = client.result("scene.mutate", different)
            self.assertEqual(mismatch["state"], "payload_mismatch")
            self.assertFalse(mismatch["outcome"]["ok"])
            rejected = self.mutation(client, intent["operation"], intent["expected_revision"])
            failure = client.result("scene.mutate", rejected)
            self.assertEqual(failure["state"], "recorded")
            self.effect(failure, ok=False)
            self.assertEqual(client.result("scene.mutate", rejected)["state"], "replayed")
            state = client.result("scene.mutation_status")
            future = self.mutation(client, intent["operation"])
            future["mutation_id"]["sequence"] = str(int(state["next"]["sequence"]) + 1)
            self.assertEqual(client.result("scene.mutate", future)["state"], "out_of_order")
            # Native retention defaults to 32 entries; evicted outcomes stay unknown.
            for _ in range(33):
                self.edit(client, intent["operation"]["command"])
            expired = client.result("scene.mutation_outcome", {"mutation_id": intent["mutation_id"]})
            self.assertEqual(expired["state"], "unknown_outcome")
            self.assertLessEqual(client.result("scene.mutation_status")["retained_entries"], 32)
            client.finish()  # Dirty EOF releases the lock; it never saves automatically.
        self.assertEqual(self.scene_path.read_bytes(), original_bytes)
        with self.client() as client:
            foreign = client.result("scene.mutate", intent)
            self.assertEqual(foreign["state"], "unknown_outcome")
            self.assertFalse(client.result("project.status")["dirty"])
            client.finish()

    def test_atomic_validation_and_revision_bound_cursors(self):
        with self.client() as client:
            base = client.result("project.status")
            page = client.result("scene.query", {"page_size": 1})
            batch = {"id": BATCH, "commands": [
                {"type": "set_name", "entity_id": pipes.ENTITIES[0], "name": "Must roll back"},
                {"type": "reparent_entity", "entity_id": pipes.ENTITIES[0],
                 "parent_id": pipes.ENTITIES[0], "mode": "keep_local"}]}
            intent = self.mutation(client, {"type": "batch", "batch": batch})
            self.effect(client.result("scene.mutate", intent), ok=False)
            self.assertEqual(client.result("project.status")["revision"], base["revision"])
            self.assertEqual(self.inspect(client, pipes.ENTITIES[0])["name"], "Root")
            self.assertEqual(client.result("scene.history")["undo_entries"], 0)
            # Unknown command fields reject at the wire without consuming native sequence.
            state = client.result("scene.mutation_status")
            malformed = self.mutation(client, {"type": "command", "command": {
                "type": "delete_entity", "entity_id": pipes.ENTITIES[0], "typo": True}})
            self.rpc_error(client.call("scene.mutate", malformed))
            self.assertEqual(client.result("scene.mutation_status"), state)
            continued = client.result("scene.continue", {"cursor": page["next_cursor"]})
            self.edit(client, {"type": "set_name", "entity_id": pipes.ENTITIES[0], "name": "Changed"})
            self.rpc_error(client.call("scene.continue", {"cursor": continued["next_cursor"]}), "conflict")
            self.rpc_error(client.call("scene.history", {"expected_revision": base["revision"]}), "conflict")
            client.finish()

    def test_external_edits_save_conflicts_and_explicit_reload(self):
        with self.client() as client:
            self.edit(client, {"type": "set_name", "entity_id": pipes.ENTITIES[0], "name": "Unsaved"})
            status = client.result("project.status")
            external = self.scene_path.read_bytes() + b"\n"
            self.scene_path.write_bytes(external)
            self.rpc_error(client.call("scene.save", {"expected_revision": status["revision"]}), "conflict")
            self.rpc_error(client.call("scene.reload", {"expected_revision": status["revision"]}), "conflict")
            self.assertEqual(self.scene_path.read_bytes(), external)
            self.assertEqual(self.inspect(client, pipes.ENTITIES[0])["name"], "Unsaved")
            scope = client.result("scene.mutation_status")["scope"]
            reloaded = client.result("scene.reload", {"expected_revision": status["revision"], "unsaved": "discard"})
            self.assertFalse(reloaded["dirty"])
            self.assertNotEqual(reloaded["revision"]["scene_instance"], status["revision"]["scene_instance"])
            self.assertEqual(client.result("scene.mutation_status")["scope"], scope)
            self.assertEqual(client.result("scene.history")["undo_entries"], 0)
            self.assertEqual(self.inspect(client, pipes.ENTITIES[0])["name"], "Root")
            # Equal semantic content with different bytes is still an external project edit.
            project_bytes = self.project_path.read_bytes()
            self.project_path.write_bytes(project_bytes + b"\n")
            self.rpc_error(client.call("scene.save", {"expected_revision": reloaded["revision"]}), "conflict")
            self.rpc_error(client.call("scene.reload", {"expected_revision": reloaded["revision"]}), "conflict")
            self.rpc_error(client.call("text.write", {"path": "scripts/demo.lua", "text": "return 1\n",
                                                       "expected_revision": None}), "conflict")
            self.assertFalse((self.root / "scripts/demo.lua").exists())
            self.project_path.write_bytes(project_bytes)
            self.save(client)
            self.edit(client, {"type": "set_name", "entity_id": pipes.ENTITIES[0], "name": "Discard me"})
            dirty = client.result("project.status")
            self.project_path.write_bytes(project_bytes + b"\n")
            self.rpc_error(client.call("project.close", {"unsaved": "discard"}))
            self.rpc_error(client.call("project.close", {"unsaved": "discard",
                                                          "expected_revision": reloaded["revision"]}), "conflict")
            self.assertTrue(client.result("project.status")["dirty"])
            self.assertEqual(client.result("project.close", {"unsaved": "discard",
                                                               "expected_revision": dirty["revision"]}), {"open": False})
            client.result("project.open", {"path": "FeatureWorld.sharkproject"})
            self.assertEqual(self.inspect(client, pipes.ENTITIES[0])["name"], "Root")
            client.finish()

    def test_scoped_text_revision_conflict_and_typed_path_protection(self):
        with self.client() as client:
            initial = client.result("project.status")
            created = client.result("text.write", {"path": "scripts/demo.lua", "text": "-- \u96ea\nreturn 1\n",
                                                    "expected_revision": None})
            self.assertTrue(created["publication"]["published"])
            read = client.result("text.read", {"path": "scripts/demo.lua"})
            self.assertEqual(read["text"], "-- \u96ea\nreturn 1\n")
            self.rpc_error(client.call("text.write", {"path": "scripts/other.lua", "text": "wrong",
                                                       "expected_revision": read["revision"]}), "conflict")
            self.rpc_error(client.call("text.write", {"path": "scripts/demo.lua", "text": "wrong",
                                                       "expected_revision": None}), "conflict")
            (self.root / "scripts/demo.lua").write_bytes(b"-- external\n")
            self.rpc_error(client.call("text.write", {"path": "scripts/demo.lua", "text": "wrong",
                                                       "expected_revision": read["revision"]}), "conflict")
            fresh = client.result("text.read", {"path": "scripts/demo.lua"})
            written = client.result("text.write", {"path": "scripts/demo.lua", "text": "return 2\n",
                                                    "expected_revision": fresh["revision"]})
            self.assertNotEqual(written["revision"], fresh["revision"])
            self.assertEqual((self.root / "scripts/demo.lua").read_bytes(), b"return 2\n")
            for path in ("../escape.lua", "FeatureWorld.sharkproject", "scenes/FeatureWorld.sharkscene",
                         "scripts/.shark-write.lock", "scripts/binary.bin", "Scripts/alias.lua"):
                self.rpc_error(client.call("text.write", {"path": path, "text": "bad",
                                                           "expected_revision": None}))
            self.rpc_error(client.call("text.write", {"path": "scripts/nul.lua", "text": "\0",
                                                       "expected_revision": None}))
            # A full valid script exceeds the older source-JSON 4096-byte string bound.
            large = pipes.request("text.write", {"path": "scripts/large.lua", "text": "x" * 32768,
                                                  "expected_revision": None}, "large")
            writer, failures = client.send_large(pipes.encoded(large) + b"\n")
            self.assertIn("result", client.row())
            writer.join(timeout=1)
            self.assertFalse(writer.is_alive() or failures)
            self.assertEqual((self.root / "scripts/large.lua").stat().st_size, 32768)
            self.assertEqual(client.result("project.status")["revision"], initial["revision"])
            self.assertFalse(client.result("project.status")["dirty"])
            self.assertEqual(client.result("scene.history")["undo_entries"], 0)
            # Four immutable text observations remain; pressure never silently evicts them.
            for _ in range(28):
                client.result("text.read", {"path": "scripts/demo.lua"})
            self.rpc_error(client.call("text.read", {"path": "scripts/demo.lua"}), "conflict")
            released = client.result("text.release", {"revision": created["revision"]})
            self.assertTrue(released["released"])
            self.rpc_error(client.call("text.release", {"revision": created["revision"]}), "conflict")
            self.assertEqual(client.result("text.read", {"path": "scripts/demo.lua"})["text"], "return 2\n")
            client.finish()
        # Source kinds use headers, not extensions: a declared scene may end in .lua.
        project = json.loads(self.project_path.read_text(encoding="utf-8"))
        project["scenes"][0]["path"] = "scripts/typed.lua"
        (self.root / "scripts/typed.lua").write_bytes(self.scene_path.read_bytes())
        self.project_path.write_text(json.dumps(project), encoding="utf-8")
        with self.client() as client:
            self.rpc_error(client.call("text.write", {"path": "scripts/typed.lua", "text": "return 0",
                                                       "expected_revision": None}), "conflict")
            self.rpc_error(client.call("text.read", {"path": "scripts/typed.lua"}), "conflict")
            client.finish()

    def test_project_creation_and_existing_file_preservation(self):
        params = {"path": "New.sharkproject", "scene_path": "scenes/New.sharkscene", "name": "New world",
                  "project_id": "40000000-0000-4000-8000-000000000001",
                  "world_id": "40000000-0000-4000-8000-000000000002",
                  "scene_id": "40000000-0000-4000-8000-000000000003"}
        with self.client(opened=False) as client:
            created = client.result("project.create", params)
            self.assertTrue(created["success"], created)
            self.assertTrue(created["published"]["scene"]["published"])
            self.assertTrue(created["published"]["project"]["published"])
            status = client.result("project.status")
            self.assertEqual(status["project_id"], params["project_id"])
            self.assertFalse(status["dirty"])
            self.assertEqual(client.result("scene.query")["entities"], [])
            self.edit(client, {"type": "create_entity", "entity_id": ENTITY, "name": "Start"})
            self.save(client)
            client.result("project.close")
            before = (self.root / "New.sharkproject").read_bytes()
            failed = client.call("project.create", params)
            self.assertTrue("error" in failed or not failed["result"]["success"], failed)
            self.assertEqual((self.root / "New.sharkproject").read_bytes(), before)
            self.assertEqual(client.result("project.status"), {"open": False})
            client.result("project.open", {"path": params["path"]})
            self.assertEqual(self.inspect(client)["name"], "Start")
            client.finish()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--author", type=Path, required=True)
    parser.add_argument("--project", type=Path, default=pipes.ROOT / "assets/FeatureWorld/FeatureWorld.sharkproject")
    args, remaining = parser.parse_known_args()
    args.author, args.project = args.author.resolve(), args.project.resolve()
    pipes.ARGS = args
    unittest.main(argv=[sys.argv[0], *remaining])
