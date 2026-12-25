# ADR 0083. One HUD snapshot per play session

Accepted 2026-12-25 for 23e. Extends [offline play](0082-packaged-runtime-play.md)
and the [scene viewport](0035-offscreen-scene-viewport.md) under
[the rendering conventions](0005-simulation-and-rendering.md).

## Decision

A client callback can replace a score and three display flags. Preserve the
previous complete snapshot through a fault. Publish after successful init
or completion of the whole simulation step, including contact dispatch.
Each host combines its manual pause state with the script flag. Retain the
result in the original terminal receipts. The inputs and labels cannot
modify server state. This keeps the [Lua and terminal API](../play-hud.md)
independent of window size, font files and native graphics.

EngineClient embeds the original bitmap alphabet. A bounded set of labels
needs only integer glyph placement and horizontal runs. The same CPU packer
adds one final unlit draw to the active play viewport in Editor and Runtime.
Use clip coordinates, an identity matrix, disabled face culling and disabled
depth tests and writes. Charge geometry and submission budgets before
extending the buffers. Preserve depth readback under the text. Linear colors
use the existing output transfer. No new shader or Editor dependency enters
the package. Include exact font provenance and license in Runtime packages.

## Consequences

The HUD is separate from scene revision and world coordinates. A paused
frame, HUD-only update or resize can require new presentation data with
the same scene revision. Runtime compares the installed display to the latest
snapshot and uses the existing completion and replacement path. GUI reuse
also checks draw policy. The package completion report continues counting
scene draws separately from the overlay. A full scene at the geometry or
draw limit may reject adding a HUD. Repacking changed frames is a cost of
this initial implementation.

This alphabet and fixed layout cover the four messages for offline play.
M07 owns the broader RPG interface. Assignment 31 owns final cooking.
