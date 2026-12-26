"""Source JSON is pinned, private to Tools and absent from protected builds."""

import argparse
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
from source_document_dependency import populate


class SourceDocumentDependencyTests(unittest.TestCase):
    def test_population_rejects_missing_added_and_modified_inputs(self):
        with tempfile.TemporaryDirectory(prefix="shark-json-source-integrity-", dir=OPTIONS.scratch_parent) as temporary:
            build = Path(temporary)
            original = populate(build, OPTIONS.json_archive)
            self.assertEqual(populate(build, OPTIONS.json_archive), original)
            source = build / "_deps/json-src"
            header = source / "include/nlohmann/json.hpp"
            content = header.read_bytes()
            for mutation in ("missing", "modified", "added"):
                with self.subTest(mutation=mutation):
                    if mutation == "missing":
                        header.unlink()
                    elif mutation == "modified":
                        header.write_bytes(content + b"// changed\n")
                    else:
                        (source / "extra.hpp").write_text("// injected\n", encoding="utf-8")
                    with self.assertRaisesRegex(ValueError, "Populated JSON source"):
                        populate(build, OPTIONS.json_archive)
                    header.write_bytes(content)
                    (source / "extra.hpp").unlink(missing_ok=True)

    def configure(self, extra, expected=None, *, tools=True, client=False, editor=False, drift=False):
        with tempfile.TemporaryDirectory(prefix="shark-source-dependencies-", dir=OPTIONS.scratch_parent) as temporary:
            build = Path(temporary) / "build"
            command = [OPTIONS.cmake, "-S", str(ROOT), "-B", str(build), "-G", "Ninja",
                       f"-DCMAKE_MAKE_PROGRAM={OPTIONS.ninja}",
                       f"-DCMAKE_CXX_COMPILER={OPTIONS.compiler}",
                       f"-DCMAKE_C_COMPILER={OPTIONS.c_compiler}",
                       f"-DSHARK_BUILD_CLIENT={'ON' if client else 'OFF'}",
                       f"-DSHARK_BUILD_EDITOR={'ON' if editor else 'OFF'}",
                       f"-DSHARK_BUILD_TOOLS={'ON' if tools else 'OFF'}",
                       f"-DSHARK_BUILD_SERVER={'ON' if OPTIONS.sqlite_archive else 'OFF'}", "-DSHARK_BUILD_TESTS=OFF",
                       "-DSHARK_NATIVE_WINDOW=OFF", "-DSHARK_NATIVE_GRAPHICS=OFF",
                       "-DFETCHCONTENT_FULLY_DISCONNECTED=ON", "-DCMAKE_EXPORT_COMPILE_COMMANDS=ON",
                       f"-DSHARK_ENTT_ARCHIVE={OPTIONS.entt_archive}",
                       f"-DSHARK_GLM_ARCHIVE={OPTIONS.glm_archive}",
                       f"-DSHARK_MBEDTLS_ARCHIVE={OPTIONS.mbedtls_archive}",
                       f"-DSHARK_JOLT_ARCHIVE={OPTIONS.jolt_archive}",
                       f"-DSHARK_LUA_ARCHIVE={OPTIONS.lua_archive}",
                       f"-DSHARK_JSON_ARCHIVE={OPTIONS.json_archive}",
                       f"-DSHARK_CGLTF_ARCHIVE={OPTIONS.cgltf_archive}",
                       f"-DSHARK_IMAGE_ARCHIVE={OPTIONS.image_archive}",
                       f"-DSHARK_AUDIO_ARCHIVES={OPTIONS.audio_archives}",
                       *([f"-DSHARK_SQLITE_ARCHIVE={OPTIONS.sqlite_archive}"] if OPTIONS.sqlite_archive else []), *extra]
            result = subprocess.run(command, text=True, capture_output=True, timeout=120)
            output = result.stdout + result.stderr
            if expected:
                self.assertNotEqual(result.returncode, 0, output)
                self.assertIn(expected, " ".join(output.split()))
                self.assertFalse((build / "_deps").exists(), output)
                return
            self.assertEqual(result.returncode, 0, output)
            dependencies = {path.name for path in (build / "_deps").iterdir()}
            expected_dependencies = {"entt-src", "entt-build", "entt-subbuild", "glm-src", "glm-build",
                                     "glm-subbuild", "mbedtls-src", "mbedtls-build", "jolt-src", "jolt-build", "lua-src"}
            if tools:
                expected_dependencies.add("json-src")
                expected_dependencies.add("cgltf-src")
                expected_dependencies.update(("stb_image-src", "dr_wav-src", "libogg-src", "libvorbis-src"))
            if client or tools:
                expected_dependencies.add("miniaudio-src")
            if OPTIONS.sqlite_archive:
                expected_dependencies.add("sqlite-src")
            self.assertEqual(dependencies, expected_dependencies)
            cache = (build / "CMakeCache.txt").read_text(encoding="utf-8")
            self.assertNotIn("JSON_BuildTests:", cache)
            self.assertNotIn("JSON_Install:", cache)
            graph_path = next(build.glob("shark-target-graph-*.cmake"))
            graph = graph_path.read_text(encoding="utf-8")
            commands = json.loads((build / "compile_commands.json").read_text(encoding="utf-8"))
            self.assertEqual([Path(item["file"]) for item in commands if Path(item["file"]).name == "sharedbook.c"],
                             [build / "shark-audio-patches/sharedbook.c"] if tools else [])
            tool_commands = []
            json_cli_sources = {
                ROOT / "engine_tools/src/client_export_main.cpp": "ExportContent",
                ROOT / "engine_tools/src/authoring_main.cpp": "SharkAuthor",
            } if tools else {}
            observed_json_cli_sources = set()
            for entry in commands:
                source = Path(entry["file"])
                command_text = entry["command"].replace("\\", "/")
                if OPTIONS.compiler.lower().endswith(("cl", "cl.exe")):
                    exception_flags = list(re.finditer(r"(?:^|\s)(?:/|-)EH([ascr-]+)(?=\s|$)", command_text))
                    c_linkage_unwind = [flag for flag in exception_flags if flag.group(1) == "c-"]
                    if source == ROOT / "engine_tools/src/gltf_source.cpp":
                        standard_unwind = [flag for flag in exception_flags if flag.group(1) == "sc"]
                        self.assertTrue(standard_unwind, command_text)
                        self.assertEqual(len(c_linkage_unwind), 1, command_text)
                        self.assertGreater(c_linkage_unwind[0].start(), standard_unwind[-1].start(), command_text)
                    else:
                        self.assertFalse(c_linkage_unwind, command_text)
                tools_library = "CMakeFiles/EngineTools.dir/" in command_text
                json_cli = source in json_cli_sources
                if tools_library:
                    self.assertTrue(source.is_relative_to(ROOT / "engine_tools"), command_text)
                    tool_commands.append(entry)
                if json_cli:
                    self.assertIn("CMakeFiles/" + json_cli_sources[source] + ".dir/", command_text)
                    observed_json_cli_sources.add(source)
                if tools_library or json_cli:
                    self.assertIn("/json-src/include", command_text)
                    self.assertIn("JSON_USE_IMPLICIT_CONVERSIONS=0", command_text)
                    system_flag = (r"(?:/|-)external:I" if OPTIONS.compiler.lower().endswith(("cl", "cl.exe"))
                                   else r"-isystem\s+")
                    self.assertRegex(command_text, system_flag + r'"?' +
                                     re.escape((build / "_deps/json-src/include").as_posix()))
                else:
                    self.assertNotIn("json-src", command_text)
                    self.assertNotIn("JSON_USE_IMPLICIT_CONVERSIONS", command_text)
                codec_source = "CMakeFiles/SharkAudioCodecs.dir/" in command_text
                mixer_source = any("CMakeFiles/" + target + ".dir/" in command_text
                                    for target in ("SharkMiniaudio", "EngineAudio"))
                native_source = any("CMakeFiles/" + target + ".dir/" in command_text
                                    for target in ("SharkMiniaudioWasapi", "EngineAudioWasapi"))
                self.assertEqual("MA_NO_DEVICE_IO" in command_text, mixer_source, command_text)
                for flag in ("MA_ENABLE_ONLY_SPECIFIC_BACKENDS", "MA_ENABLE_WASAPI"):
                    self.assertEqual(flag in command_text, native_source, command_text)
                mixer_source |= native_source
                self.assertEqual("miniaudio-src" in command_text, mixer_source, command_text)
                self.assertEqual("MA_NO_DECODING" in command_text, mixer_source, command_text)
                for dependency in ("dr_wav-src", "libogg-src", "libvorbis-src", "DR_WAV_NO_STDIO"):
                    self.assertEqual(dependency in command_text, tools_library or codec_source, command_text)
                for dependency in ("cgltf-src", "stb_image-src"):
                    if tools_library:
                        self.assertRegex(command_text, system_flag + r'"?' +
                                         re.escape((build / "_deps" / dependency).as_posix()))
                    else:
                        self.assertNotIn(dependency, command_text)
            self.assertEqual(observed_json_cli_sources, set(json_cli_sources))
            expected_sources = {
                ROOT / "engine_tools/src/build_info.cpp",
                ROOT / "engine_tools/src/source_document.cpp",
                ROOT / "engine_tools/src/prefab_instance.cpp",
                ROOT / "engine_tools/src/authored_scene.cpp",
                ROOT / "engine_tools/src/transform_manipulation.cpp",
                ROOT / "engine_tools/src/project_files.cpp",
                ROOT / "engine_tools/src/project_files_native.cpp",
                ROOT / "engine_tools/src/asset_catalog.cpp",
                ROOT / "engine_tools/src/asset_cache_format.cpp",
                ROOT / "engine_tools/src/asset_import.cpp",
                ROOT / "engine_tools/src/audio_asset.cpp",
                ROOT / "engine_tools/src/audio_decode.cpp",
                ROOT / "engine_tools/src/gltf_source.cpp",
                ROOT / "engine_tools/src/gltf_image_decoder.cpp",
                ROOT / "engine_tools/src/gltf_asset.cpp",
                ROOT / "engine_tools/src/character_presentation.cpp",
                ROOT / "engine_tools/src/scene_runner.cpp",
                ROOT / "engine_tools/src/feature_world.cpp",
                ROOT / "engine_tools/src/prepared_content.cpp",
                ROOT / "engine_tools/src/client_export.cpp",
                ROOT / "engine_tools/src/authoring_protocol.cpp",
                ROOT / "engine_tools/src/authoring_wayfarer.cpp",
                ROOT / "engine_tools/src/authoring_physics.cpp",
                ROOT / "engine_tools/src/authoring_prefabs.cpp",
                ROOT / "engine_tools/src/authoring_world_cells.cpp",
                ROOT / "engine_tools/src/authoring_wire.cpp",
                ROOT / "engine_tools/src/authoring_assets.cpp",
                ROOT / "engine_tools/src/authoring_asset_wire.cpp",
                ROOT / "engine_tools/src/authoring_run.cpp",
                ROOT / "engine_tools/src/authoring_execution_wire.cpp",
                ROOT / "engine_tools/src/authoring_export.cpp",
                ROOT / "engine_tools/src/export_content_stage.cpp",
            } if tools else set()
            self.assertEqual({Path(entry["file"]) for entry in tool_commands}, expected_sources)
            if tools:
                self.assertIn("SHARK_DOMAIN_nlohmann_json [==[authoring]==]", graph)
                self.assertIn("SHARK_DOMAIN_nlohmann_json::nlohmann_json [==[authoring]==]", graph)
                self.assertIn("SHARK_DOMAIN_SharkCgltf [==[authoring]==]", graph)
                self.assertIn("SHARK_DOMAIN_Shark::Cgltf [==[authoring]==]", graph)
                self.assertIn("SHARK_DOMAIN_SharkStbImage [==[authoring]==]", graph)
                self.assertIn("SHARK_DOMAIN_Shark::StbImage [==[authoring]==]", graph)
            else:
                self.assertNotIn("nlohmann", graph)
                self.assertNotIn("SharkCgltf", graph)
                self.assertNotIn("Shark::Cgltf", graph)
                self.assertNotIn("SharkStbImage", graph)
                self.assertNotIn("Shark::StbImage", graph)
                self.assertNotIn("SHARK_IMAGE_SOURCE_DIR:", cache)
                self.assertNotIn("SHARK_JSON_SOURCE_DIR:", cache)
                self.assertNotIn("SHARK_CGLTF_SOURCE_DIR:", cache)
            check = subprocess.run([OPTIONS.cmake, "-DSHARK_GRAPH=" + str(graph_path), "-P",
                                    str(ROOT / "cmake/CheckRuntimeBoundary.cmake")],
                                   text=True, capture_output=True, timeout=15)
            self.assertEqual(check.returncode, 0, check.stdout + check.stderr)
            if drift:
                header = build / "_deps/json-src/include/nlohmann/json.hpp"
                header.write_bytes(header.read_bytes() + b"\n// unexpected modification\n")
                retry = subprocess.run(command, text=True, capture_output=True, timeout=120)
                self.assertNotEqual(retry.returncode, 0)
                self.assertIn("Populated JSON source differs", retry.stdout + retry.stderr)

    def test_cpu_authoring_without_editor_or_client_uses_verified_private_json(self):
        self.configure([], drift=True)

    def test_editor_consumer_does_not_inherit_json(self):
        if not OPTIONS.client_audio:
            self.skipTest("Editor graph needs the locked Client input")
        self.configure([], client=True, editor=True)

    def test_core_server_and_runtime_ignore_unneeded_json_inputs(self):
        # One CPU graph contains Core, Server and Runtime; the existing separate
        # server-only dependency fixture also verifies its exact population.
        self.configure(["-DSHARK_JSON_ARCHIVE=missing-json-archive",
                        f"-DFETCHCONTENT_SOURCE_DIR_JSON={ROOT}",
                        "-DSHARK_CGLTF_ARCHIVE=missing-cgltf-archive",
                        "-DSHARK_IMAGE_ARCHIVE=missing-image-archive",
                        f"-DFETCHCONTENT_SOURCE_DIR_STB_IMAGE={ROOT}",
                        f"-DFETCHCONTENT_SOURCE_DIR_CGLTF={ROOT}"], tools=False, client=OPTIONS.client_audio)

    def test_editor_requires_tools_before_dependency_population(self):
        self.configure([], "SHARK_BUILD_EDITOR requires SHARK_BUILD_TOOLS=ON",
                       tools=False, client=True, editor=True)

    def test_source_overrides_and_invalid_archives_reject_before_population(self):
        cases = [(["-DSHARK_JSON_ARCHIVE="], "Offline JSON population requires SHARK_JSON_ARCHIVE"),
                 (["-DSHARK_JSON_ARCHIVE=missing-json-archive"], "Offline JSON population requires"),
                 ([f"-DSHARK_JSON_ARCHIVE={ROOT / 'dependencies.lock.json'}"], "JSON archive SHA-256 differs"),
                 ([f"-DSHARK_JSON_ARCHIVE={ROOT}"], "must name a regular locked archive")]
        for name in ("FETCHCONTENT_SOURCE_DIR_JSON", "FETCHCONTENT_SOURCE_DIR_NLOHMANN_JSON",
                     "nlohmann_json_DIR", "JSON_SOURCE_DIR"):
            cases.append(([f"-D{name}={ROOT}"], "Unverified JSON source override"))
        for arguments, diagnostic in cases:
            with self.subTest(arguments=arguments):
                self.configure(arguments, diagnostic)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("cmake", "ninja", "compiler", "c-compiler"):
        parser.add_argument("--" + option, required=True)
    for option in ("mbedtls-archive", "jolt-archive", "lua-archive", "entt-archive", "glm-archive", "json-archive", "cgltf-archive", "image-archive"):
        parser.add_argument("--" + option, type=Path, required=True)
    parser.add_argument("--scratch-parent", type=Path, required=True)
    parser.add_argument("--sqlite-archive", type=Path)
    parser.add_argument("--audio-archives", type=Path)
    parser.add_argument("--client-audio", action="store_true")
    OPTIONS, remaining = parser.parse_known_args()
    OPTIONS.scratch_parent.mkdir(parents=True, exist_ok=True)
    unittest.main(argv=[__file__, *remaining])
