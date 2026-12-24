# Skeletal character assets

M06a covers CPU import, validation, development cache publication and reload.
See [ADR 0070](architecture/0070-character-assets.md) and the
[M06 checkpoints](roadmap/character-animation-plan.md). M06b evaluates poses
and playback from the checked Core value. See [Character animation](character-animation.md).

For optional saved poses, equipment and detail settings, see
[Character authoring](character-authoring.md). Existing metadata without
the profile keeps the same normalized settings and development key.

## Import a rig

Use `asset.importers` or the Editor Assets panel to discover
`shark.gltf-character`, kind `gltf-character`, version 1. Use a client target.
The [two-joint fixture](../tests/fixtures/gltf_character/README.md) has a root
`rig.gltf` and one buffer `rig.bin`. Give each source its own adjacent metadata
file. Use `shark.gltf-resource`, kind `gltf-resource`, with empty settings and no
dependencies for the buffer. For the root, include the buffer's AssetId in
`dependencies` and use the same ID in the resource mapping.

```json
{
  "path": "models/rig.gltf",
  "scene": 0,
  "resources": [
    {"path": "models/rig.bin", "asset": "06000000-0000-4000-8000-000000000002"}
  ]
}
```

These are logical aliases. Only the project owner reads files. A self-contained
GLB needs just its logical path. Scene selection defaults to the declared scene
or scene zero. Use the same [metadata and catalog operations](authoring-protocol.md)
and [jobs](asset-import-jobs.md) as for static glTF. Refresh the catalog with
both sidecars, submit the root at the current catalog and cache revisions,
drain a ready result, inspect the resulting key and take the terminal job.
Cancellation, changed dependencies and invalid replacement data preserve the
last valid publication. Recheck freshness before use.

## Supported data

The importer extends [glTF source validation](gltf-source.md),
[geometry](gltf-geometry.md), [textures](gltf-textures.md) and
[materials](gltf-assets.md). All their independent source, parser, work and
image limits still apply. The static importer continues to reject rigs.

| Inventory | Character v1 limit |
| --- | --- |
| Selected nodes, parent first | 4,096 |
| Source skins | 64, with at least one bound in the selected scene |
| Joints per skin | 1 to 128 |
| Influences per skinned vertex | Four lanes in one set |
| Clips | 0 to 64 |
| Tracks and keys across clips | 4,096 tracks and 65,536 keys |
| Time in seconds | 0 to 3,600 inclusive |
| Node, skin and clip names | 256 UTF-8 bytes each, no control characters |
| Core value and Tools appearance | 16 MiB logical decoded storage each |
| Encoded development artifact | 2 MiB including envelope and metadata |

Limits apply together. A valid CPU value may exceed the byte budget for
publication. Logical storage excludes allocator overhead and conversion scratch.
The [cache](asset-import-cache.md) retains the existing 16 MiB closure limit.

- Parent, mesh, skin, joint and track references use dense asset-local indices.
  Source indices preserve correspondence. Names are optional labels. Keep all
  selected ancestors and shared meshes. Unused skins are omitted after structural
  checks. Joints must be unique, share a root and descend from the explicit
  skeleton root when present. Inverse binds are column-major FLOAT MAT4 values,
  one per joint in palette order, with identity defaults when the accessor is
  absent. Core checks affine form, finiteness and reliable inversion.
- Every skinned primitive pairs unnormalized unsigned byte or short VEC4
  `JOINTS_0` with FLOAT or normalized unsigned byte or short VEC4 `WEIGHTS_0`.
  Each lane indexes every bound palette, including zero-weight lanes. Repeated
  positive joints reject. Integer weights must sum to 255 or 65,535. Finite
  float weights are in [0, 1] and must sum to one within 1e-5. Accepted weights
  are normalized. Validate effective sparse data including unreferenced vertices,
  then copy influences to the final split corners. Rigid primitives have no
  influences. A single mesh cannot mix rigid and skinned bindings.
- All clips must target selected TRS nodes. One track per node and path per
  clip. Each nonempty track has strictly increasing FLOAT seconds with matching
  min and max. Keep STEP or LINEAR, defaulting to LINEAR. Translation and scale
  store FLOAT xyz with a zero fourth component. Scale magnitude must reach
  1e-6 on every axis. LINEAR scale cannot cross zero.
- Rotation keys use xyzw, preserving the source sign for later interpolation.
  Accept unit FLOAT quaternions within 1e-4. Normalized signed or unsigned
  byte and short rotation keys allow the larger of that tolerance and one
  quantization step before normalization. Rest rotations also require a unit
  quaternion within 1e-4. Matrix nodes can supply decomposable rest transforms
  but cannot be animation targets.
- Additional influence sets, morphs, CUBICSPLINE and unsupported required
  extensions reject. There is no retargeting or gameplay event execution.

## Code and storage

In [EngineTools](../engine_tools/include/shark/tools/gltf_character.hpp),
`convert_gltf_character` takes immutable source snapshots, a non-built-in
AssetId and optional scene settings. It returns an owned Core value.
`decode_gltf_character_asset` returns that character and a complete authoring
view with source reports, converted textures, mip chains, materials and geometry.
`prepare_character_asset` checks the full cache candidate and requested asset
identity before returning the original embedded Core bytes.

Both v1 formats use little-endian fields, eight magic bytes, a 32-bit version
and a SHA-256 digest of the remaining bytes. Readers check counts, lengths,
references, semantic values and exact exhaustion. Unknown versions reject.

1. The Tools cache format `SHKGLC01` contains a length-prefixed Core character
   and the static authoring metadata without vertex/index arrays. Reconstruct
   the appearance once in mesh and primitive order. Require agreement on the
   hierarchy, exact local TRS, material color and sidedness. Bounds describe
   undeformed geometry only.
2. [Core](../engine/core/include/shark/character_asset.hpp) provides
   `validate_character_asset`, `encode_character_asset` and
   `decode_character_asset`. Its `SHKCHAR1` payload contains a length-prefixed
   prepared mesh with the AssetId, followed by nodes, skins, aligned primitive
   influences and clips. Core needs no authoring source, parser or GPU. The
   prepared material subset contains base color and sidedness.

Keep visual root motion separate from authoritative movement. Importing or
decoding an asset does not spawn an actor, run a clip, change collisions or
publish player state. The static scene and package pipelines remain unchanged.
