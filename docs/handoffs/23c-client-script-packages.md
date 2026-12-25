# 23c. Client script packages

2026-12-25. Started on clean `main` at `7711fed`, after
[23b](23b-play-input.md). Third of the [input and HUD checkpoints](../roadmap/input-hud-plan.md).

## Delivered

Saved export and configured `scene.export` now collect the enabled Script
references from the prepared startup scene. Both require explicit client
metadata and notice coverage. They check source and sidecar revisions again
before publication. A retained catalog must agree by ID and by path.
Preview still works without export metadata. See [ADR 0081](../architecture/0081-client-script-packages.md)
and the [sidecar example and binary format](../standalone-export.md#client-scripts).

Core adds `PreparedScript`, bundle encode/decode and Scene validation.
Startup descriptor and content record v2 identify one bundle. Without
enabled scripts both stay v1. Source scene, prepared scene v4, package
manifest, export report and inspection report versions are unchanged.
`LoadedPreparedPackage::scripts` owns the validated sources. The Python
packager checks bundle identities, bounds and attribution. Native inspection
also checks the exact path set and enabled instance count. No script is
compiled or run. Runtime still rejects launching any Script component.

Coverage maps REQ-23 to the existing export, packaging and authoring fixtures.
The existing ignored build and evidence roots cover all outputs. No new
ignore rule or dependency was needed.

## Verification

Used `tools/windows_dev.ps1` with `cmake --build --preset windows-debug` for
Tests, PreparedStartupTests, CoreLuaTests, ScriptRuntimeTests, ClientExportTests,
AuthoringProtocolTests, RuntimeScenePrepare, Runtime, ExportContent, SharkAuthor
and SceneRunner. Also built `--preset runtime-only --target Runtime` in Release.
Selected CTest groups by name with `-R`, `--no-tests=error`, `--output-on-failure`
and `--output-junit`. Local evidence is under `out/23c-work/`.

| Profile | Results | Evidence |
| --- | --- | --- |
| Windows Debug | 12/12 in 44.68 s. Lua, scripts, startup, package loading and launch, export, authoring protocol and subprocesses, packaging and dependency boundary | `debug.xml` |
| WSL Clang ASan and UBSan with leak detection | 6/6 in 8.73 s. Lua, startup, package loader, native export, worker process and boundary | `wsl/tests.xml` |
| After the catalog path check and coverage update | Windows 4/4 in 21.88 s including scene qualification and retained export controls. WSL sanitizers 2/2 in 5.19 s | `final.xml`, `wsl-final/tests.xml` |
| Extended shared-source test | Windows 1/1 in 5.64 s and WSL sanitizers 1/1 in 4.16 s. Sixteen instances share one source, seventeen reject | `bounds.xml`, `wsl-bounds/tests.xml` |

Exported a temporary FeatureWorld copy with two enabled references to
`scripts/controller.lua` through `tools/package_runtime.py export`, using
the locked CRT, development content target and MIT notice. After deleting
the source copy, relocated the Release package outside the checkout to
a Unicode path with spaces. Inspected the manifest and ran the packaged
`--check-package` via `Run-IsolatedRuntime.ps1 -Inspect` as a standard
Windows user from an empty working directory. All 44 payload files checked.
Default launch returned `capability_unavailable` before any window. A changed
bundle failed the digest check. See `export-final.json`, `manifest-final.json`,
`inspection-final.json`, `isolated-final-token.json` and `relocation-final.json`.
Temporary deployment and assembled copies were removed.

Initial wrapper argument and scratch assertion errors were corrected.
The standard-user assembly attempt failed the build check. Assembly used
the VS development environment. The old 14b shaders and local validator
receipt were stale. The existing 21e shader generation passed the current
dependency checks. No lock or validation rule changed.

## Next

23d must keep owned snapshots through Runtime scene installation and reload,
start the client ScriptRuntime, feed the same fixed input frames as play,
refresh rendered state after ticks and tear down before releasing the Scene.
Compare recorded input across hosts. Keep CPU inspection inert and reject
unpackaged scripted `--scene` launches. Script execution, GPU presentation,
HUD and manual UI were outside this step. The manual pause and
[focus backlog](../backlog.md#deferred-items) continue. Full REQ-23 stays NOT_RUN.
