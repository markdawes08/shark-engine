# Character authoring

Start with a client [glTF character](character-assets.md). Use the same
asset ID, resource aliases, sidecars and target for both front ends.
One optional `settings.presentation` object describes the saved default
pose, placement, appearance and quality. Without it the rig uses rest pose,
identity placement, white tint, full geometry and no attachments.

## Example

For the [licensed strip](../tests/fixtures/gltf_character/README.md), add
this member to the root sidecar's existing `settings` object, alongside
`path` and `resources`. Leave the buffer sidecar alone.

```json
{
  "presentation": {
    "clip": 0,
    "seconds": 0.2,
    "loop": false,
    "position": [-1.7, -0.65, 0],
    "scale": 0.8,
    "tint": [1, 0, 0, 1],
    "lod": "standard",
    "attachments": [
      {
        "socket": 7,
        "joint": 0,
        "mesh": "cube",
        "position": [0.25, 0.4, 0],
        "scale": 0.3,
        "tint": [0, 1, 0, 1]
      }
    ]
  }
}
```

| Field | Meaning |
| --- | --- |
| `clip` | Zero-based imported clip index, 0 through 63. Omit for rest. |
| `seconds`, `loop` | Require a clip. Sample 0 through 3,600 seconds, default 0. Clamp by default or loop when true. |
| `position`, `scale`, `tint` | Three scene-local coordinates in metres within ±8,192, uniform scale 0.001 through 100 and four linear RGBA channels in [0,1]. Attachments use joint-local position and scale. |
| `lod` | `full` uses original geometry. `standard` and `reduced` use the [two quality policies](character-lod.md#distance-and-error) with a generated fan and the original coarse mesh. The projection test can retain full detail. |
| `attachments` | Up to eight items. Each requires a distinct integer `socket` from 1 through 65,535, an original glTF joint node index and `mesh` of `cube` or `plane`. |

Choose the joint by its original glTF node index. The example
uses Tip at node 0. A socket inherits the full animated joint transform.
The optional fan splits each triangle at its centroid. Original split
corners survive. The centre averages positions, colours, UVs and joint
weights, merging repeated joints. More than four positive joint influences,
repeated corner indices and oversized results reject. The unlit path uses
the first corner's normal and tangent at the new centre. Use full geometry
if a source cannot be refined.

## Editor

1. In Assets load the complete inventory and select the root. Read selected
   metadata and expand **Character presentation** in the metadata editor.
   Add the profile and edit the fields. The controls and JSON edit one draft.
2. Choose **Write metadata file**, reload the complete inventory, submit
   the client import and publish the ready result. Inspect and acknowledge
   the original job. Metadata publication is separate from Scene Save and Undo.
3. Select the root again. Choose a scene camera and open **Viewport resources**.
   Match the target and choose **Preview selected character**. Supply the
   compiled `scene-skinned-vs.spv` with `--scene-skinned PATH` or place it beside
   the default shader bundle. Ordinary static views need no skin shader.
   Refresh to see the latest saved pose. Orbit, pan and zoom are available.
   End the preview to resume picking and transform handles.

## Terminal

Use the [public protocol](authoring-protocol.md) and a retained open project.
`asset.importers` exposes the nested schema on `shark.gltf-character`.
Import the original rig first to discover available clips and joints.
Call `character.prepare` with the same parameters as `asset.cache.query`.
It returns the exact key, clip indices, names and durations, original
joint node indices, attachment count, LOD policy and resolved sample time.
Rest has a null sample time.

Use `asset.metadata.read`, modify only the intended settings and submit
`asset.metadata.write` with the exact revision token. Refresh the complete
catalog and submit, drain and take the root import. Refresh expected revisions
before preparing again. After reopening a project repopulate the catalog
and use the new revision scopes. No implicit discovery or import occurs.

For a rendered file configure SharkAuthorClient's normal capture options plus
`--capture-skinned-shader PATH`. Add `character_id` to `scene.capture`.
The report includes the character ID, key, visibility, mesh decision and
total upload bytes. The scene and character inputs are rechecked before
publication. CPU-only SharkAuthor needs no graphics device.

## Boundaries

The character importer rejects unknown settings. The 4,096-byte settings
limit includes all resource aliases. Metadata writes validate profile
structure. Import and fresh preparation resolve actual clips and joints.
A failed replacement preserves the last valid artifact. Stale inputs cannot
authorize preview or capture. Both views are single saved poses. They have
no playback clock, Scene component, player authority or standalone package
entry. See [ADR 0076](architecture/0076-character-authoring-and-crowds.md)
and the [M06g evidence](handoffs/M06g-character-acceptance.md).
