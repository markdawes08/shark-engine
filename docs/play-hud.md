# Play HUD

A client script can show a score, PAUSED, GAME OVER and an R key with
RESTART. Both Editor play and [packaged Runtime](runtime-scenes.md#packaged-play)
use the same layout. The labels are display values. Your game decides when
to end a round and how to reset it.

## Lua

Call `shark.hud.show(score, paused, game_over, restart)` with four arguments.
Use a signed 32-bit Lua integer for the score or `nil` to hide it. The flags
must be booleans. For example, this controller ends a round on the third
jump and uses the default [restart binding](input-actions.md#packaged-runtime).

```lua
local score = 0

function on_init()
    shark.hud.show(score, false, false, false)
end

function on_fixed_update()
    if shark.input.action("restart").pressed then
        score = 0
    elseif score < 3 and shark.input.action("jump").pressed then
        score = score + 1
    end
    local finished = score == 3
    shark.hud.show(score, false, finished, finished)
end
```

Each call replaces all four fields. Clear them with
`shark.hud.show(nil, false, false, false)`. Client init, update, fixed update
and contact callbacks can set the HUD. Top-level code, destroy callbacks
and server scripts cannot. Use one controller per game for predictable
results. When multiple callbacks write, the last call in execution order
wins. A successful initialization or completed tick publishes the result.
A failed tick keeps the previous display, including when physics already
advanced. Explicit preview removal publishes successful exit callbacks too.

A manual pause also turns on PAUSED. Resume clears the host flag and
leaves the script flag intact. A script can show a pause menu while
processing input, but setting a label never pauses the clock. Stopping
clears the live display. Each new play session or package reload starts
with empty values before initialization.

## Terminal

Discover `capabilities.play_hud` and the `offline_play.hud` entry on
`scene.physics`. Write the client script with `text.write`, attach it with
`set_script`, then use the [play operations](physics-preview.md#terminal-operations).
Start, live status and sequenced results include a `hud` object. For the
example above, after three jump presses with a release between presses
and the clock running, the observation is

```json
{"score":3,"paused":false,"game_over":true,"restart":true}
```

The score can be null. Stop and inactive status return `hud: null`. Exact
retries and retained receipts return their original values. For C++ hosts,
`RuntimePlay::hud(manual_pause)` returns the same display state. Reading
does not advance play. Export still needs [client script metadata](standalone-export.md#client-scripts).

## Display

The top score, centered messages and bottom restart prompt use integer
pixel sizes derived from the actual framebuffer. At widths below 112 pixels
the score wraps to two lines. All combinations fit from 64 by 64 through
the scene limit of 2048 by 2048. Smaller views omit the overlay and keep
the state for the next resize. The prompt assumes the default R binding.

[Shark Five](../assets/fonts/SharkFive/provenance.json) is an original
5 by 7 bitmap alphabet with digits, a space and a minus sign. The
[glyphs](../assets/fonts/SharkFive/glyphs.inc) are embedded in EngineClient
under the [MIT license](../assets/fonts/SharkFive/LICENSE.txt).
Runtime packages carry the provenance and license under `licenses/SharkFive/`.
No external font or text library is needed. See [ADR 0083](architecture/0083-play-hud.md)
for the draw and depth rules.
