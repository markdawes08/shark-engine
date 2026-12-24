# GPU character rendering

EngineClient can draw animated characters and the static scene in the same
viewport. Each character supplies a live `CharacterAnimator` and an affine actor
placement in the scene's local frame. Pass those inputs and a precompiled skinned
vertex shader to the character overload of `make_scene_viewport_request`.
See the [viewport API](../engine/client/include/shark/client/scene_viewport.hpp),
[CPU animation contract](character-animation.md), and
[ADR 0072](architecture/0072-character-rendering.md).

Call preparation on the serialized owner of the animators. Preparation borrows
their current poses and produces an owned frame request. The resulting request
can be submitted after releasing the source poses and assets. Supply the actors
visible for this frame. For automatic visibility and mesh selection, use
[CharacterLodViewport](character-lod.md). Both routes share the same packer
and device validation. Saved character authoring follows in M06g.

An optional `CharacterAppearance` supplies body tint and rigid equipment
attached to the animated pose. The same viewport request owns the equipment
geometry and its final draw transforms. [Character appearance](character-appearance.md)

## Draws and palettes

- The viewport packs each distinct prepared primitive once across all instances
  of a shared character definition. The influence stream carries four unsigned
  16-bit joint slots and four float weights per skinned vertex. Static and rigid
  geometry in mixed frames occupies zeroed rows.
- All skinned draws of one actor that use the same skin share a palette. Each
  palette stores `joint_to_asset * inverse_bind` in skin slot order. The vertex
  shader combines four weighted asset-space positions, then applies the actor,
  camera and projection transforms. Actor placement subtracts the render
  origin exactly once during CPU preparation.
- Rigid nodes retain their full animated node transforms and existing material
  and camera parity. Skinned draws disable face culling because blended joint
  transforms can change individual triangle orientations. All draws use the
  current unlit vertex color and base-color factor with shared depth testing.
  The development profile shades positions and colors. Normal and tangent
  shading follows with the lighting pipeline.

Build the skinned vertex artifact from
[`character_scene_recipe.json`](../shaders/character_scene_recipe.json) with the
existing offline shader tool, alongside the static scene artifacts.
`ShaderInterface::scene_skinned` checks `vsSkinned`, including the unsigned
joint input and a read-only array of float4 columns in a vertex-stage storage
buffer. The existing `psScene` handles both draw types. Offline artifact
identity and spirv-val verification use the existing
[shader pipeline](shader-pipeline.md).

## Admission and lifetime

An animated request can add up to 64 characters. Combined static and character
work stays within the existing viewport geometry, draw and submitted index
limits. Each palette carries 1 to 128 joint matrices, up to 128 palettes and
4,096 matrices per frame. The palette buffers therefore hold at most 256 KiB
of matrix data per frame. The extra vertex stream holds up to 6 MiB. These
limits describe data sent to the renderer, independent of driver memory use
and frame-time targets.

The device rechecks mutable requests before native resource creation. It checks
draw ranges against every addressed vertex, including zero-weight joint slots,
and checks weights, affine matrices, shader interfaces and aggregate upload
limits. Palette arithmetic uses a conservative absolute bound on the combined
skinned position inventory. Requests that could exceed the asset-space bound
or overflow clip arithmetic reject before submission.

Skin buffers, pipeline state and draw bindings belong to the existing scene frame.
The offscreen completion waiter retains them with the target through a timeout.
Drain retires pending work. Same-extent allocation failure leaves the installed
target usable, and successful resizing retains the existing generation behavior.
The sampled GUI path compares palette data, influences and the shader when
deciding whether native resources can be reused. Synchronous offscreen views reuse a compatible
idle allocation set after successful readback. The next submission uploads
the complete current pose. See [viewport lifetime](scene-viewport.md) and
the [crowd measurements](handoffs/M06g-character-acceptance.md).
