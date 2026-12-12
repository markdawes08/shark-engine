# M06a skeletal character assets

2026-12-12 on `main`, initially clean at `43fc1d5`. Follows
[M05g](M05g-connected-world-acceptance.md). See the
[M06 checkpoints](../roadmap/character-animation-plan.md),
[ADR 0070](../architecture/0070-character-assets.md) and
[asset contract](../character-assets.md).

## Delivered

The Editor Assets service and SharkAuthor discover `shark.gltf-character`
through the existing importer registry. It consumes captured glTF or GLB and
typed resources for client targets. Static glTF keeps its own descriptor and
payload. The character path adds checked skin palettes, parent-first hierarchy,
inverse binds, four influences per vertex and bounded STEP/LINEAR TRS tracks.
Generated normals and tangents preserve the source influence mapping. Core loads
the owned `SHKCHAR1` value independently of Tools. The `SHKGLC01` development
cache keeps authoring metadata, material factors and converted texture data.

The [coverage mapping](../coverage/requirements.json) uses the original MIT
[two-joint strip](../../tests/fixtures/gltf_character/README.md), an embedded
textured GLB variant, real retained jobs and a terminal subprocess. An invalid
palette edit preserves the previous cache file byte for byte across reopening.
A corrected key replaces it. No component, Lua entry, authoring method or
player message was added.

## Verification

Evidence lives under `out/M06a-work/`. Used the existing native presets through
`tools/windows_dev.ps1` and retained WSL Ubuntu build with read-only source.
Built the named test executables and SharkAuthor using `cmake --build` with
`--parallel 2`. Listed CTest inventory before selected runs with
`--no-tests=error` and absolute JUnit outputs.

| Selection | Result |
| --- | --- |
| Windows Debug | 12/12 in `windows-tests.xml`. Editor assets, Core prepared assets, Tools prepared content, glTF source, geometry, textures, materials, assets, import, character, FeatureWorld and authoring import process. |
| WSL Clang ASan and UBSan | 8/8 in `wsl/tests.xml`. Core prepared assets plus the seven Tools tests below. Leak detection and halt on error enabled. |
| Final affected checks on both | 7/7 each in `windows-final-tests.xml` and `wsl-final/tests.xml`. Used `-R '^shark\.tools\.(gltf-(source|geometry|assets|import|character)|prepared-content|authoring-import-process)$'`. Reused unaffected results above. |
| Windows Release | 2/2 in `windows-release-tests.xml` for `shark.tools.gltf-source` and `shark.tools.gltf-character`, including the parser allocation sweeps. |
| Offline Khronos validator | 16/16 expected results in `oracle/summary.json`. Ran `node tools/check_gltf_oracle.cjs out/dependency-cache/gltf-validator-2.0.0-dev.3.10/package out/M06a-work/oracle`. The rig has zero issues. Existing tangent warnings and three named negative controls remain visible. |

The initial Debug compile caught an integer-to-float warning in test data.
Explicit float literals fixed it. Two redirected native build invocations
returned nonzero after linking with CMake diagnostics on stderr. Direct
invocations confirmed clean Debug and Release builds before accepting results.
The final checks include a rehashed payload with matching rest matrices but
different signed TRS, explicit invalid rest rotation, name allocation charges
and the GLB variant. `wsl-inspect/driver.log` records both sanitizer symbol
families for the Core codec, glTF source and cache, and both new test objects.

Selected CPU checks cover the changed import and storage paths. No renderer,
package, network or native UI run was needed for this step. Manual UI stays
paused. Reviewed `.gitignore`. Existing exclusions cover generated outputs,
and the offline source and binary fixture remain eligible for version control.
Root README, staging, commits and pushing are untouched.

## Next

M06a passes its CPU checkpoint. Full REQ-M06 stays NOT_RUN. **M06b** starts
with the checked Core value, local rest pose, ordered world transforms and
palette evaluation. Add STEP and LINEAR sampling with shortest-arc quaternion
rotation, clamp and loop endpoints, transitions and blending. Preserve unkeyed
channels and validate composed poses before publication. Keep animation separate
from gameplay authority. GPU skinning and connected authoring follow later.
