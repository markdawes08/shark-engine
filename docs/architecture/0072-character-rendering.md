# ADR 0072. Skinned draws in the scene viewport

Accepted 2026-12-12 for M06c. Extends the existing scene viewport and the
CPU character pose contract. See [ADR 0035](0035-offscreen-scene-viewport.md)
and [ADR 0071](0071-character-animation.md).

## Decision

Add an explicit viewport packing overload for asset-bound animator poses and
render-origin-relative placement. Retain shared prepared geometry and put
influences in a second vertex stream. Allocate one bounded read-only palette
buffer per actor and referenced skin. The vertex shader deforms in asset space
and applies actor placement once. Rigid draws use their composed node matrices.
Use the existing unlit pixel stage, depth target, resource owner and completion
path. Blend-dependent triangle orientation uses two-sided rasterization.

Create skinned pipeline and buffer resources only when the frame includes
skinned draws. Use the existing frame-owner retention on completion failure.
Update sampled GUI resource equality so pose changes reach the correct image
slot. See the [GPU character contract](../character-rendering.md).

## Compatibility

The skinned vertex stage has a separate offline recipe and loader profile.
Existing static scene shader bytes, package inputs and character v1 asset
formats stay compatible. The current entry point accepts an explicit actor list
for presentation. M06d adds bone attachments and equipment, and M06g connects
saved character authoring through Editor and terminal workflows.
