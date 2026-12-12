# ADR 0070. Skeletal character assets

Accepted 2026-12-12 for M06a. Extends [ADR 0006](0006-v1-profile.md),
[bounded glTF sources](0028-bounded-gltf-sources.md) and
[glTF assets](0031-gltf-material-assets.md).

## Decision

Make character conversion explicit. A static mesh reader has no way to express
skin bindings or animation channels. Keep its existing rejection behavior and
register a separate client importer, `shark.gltf-character`, with the same
resource identities, settings and publication owner. Reuse the parser, geometry,
material and image converters. Track source corners during geometry conversion so
normal and tangent generation also split influences correctly.

Core owns an independently validated [character value](../character-assets.md).
It keeps the hierarchy, including non-joint parents, separate from the ordered
joint palettes. Store local rest transforms and inverse binds independently.
An authored rest pose can differ from the bind pose. Preserve channel times and
quaternion signs for later sampling. Animation data has no gameplay authority.

The Tools artifact embeds one Core character payload and retains the richer
appearance metadata. This keeps vertices and indices single-copy on disk,
allows Core to load a character without source dependencies and preserves the
original material and texture data for future preparation. The two decoded
views have separate bounded memory costs.

## Compatibility

Both character formats start at version 1. Existing static cache keys, mesh
bytes, Scene schemas and player protocols are unchanged. Import a rig with the
new kind and importer. No migration or automatic conversion of existing assets
is required. Unknown versions and mismatched identities reject. A static
`MeshRenderer` cannot consume the character artifact. M06b evaluates poses
from these assets. M06c connects the renderer and assignment 31 owns final
cooked packaging. See [ADR 0071](0071-character-animation.md).
