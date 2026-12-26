# Audio during offline play

A [scene source](scene-audio.md) can play automatically or respond to
client Lua. Editor, SharkAuthor and Runtime use the same offline mixer.
Windows Editor Play and packaged Runtime also send each completed block to
[the default playback device](audio-output.md). SharkAuthor stays silent.

For a saved scene with an imported clip, see the
[FeatureWorld beacon and terminal example](audio-acceptance.md).

## Try a sound

1. [Import a client clip](audio-clips.md) for the target used by Play or
   Export. Include its sidecar in the catalog and keep the current cache entry.
2. Add an AudioSource to an entity and set its clip UUID. For positional
   sound, enable one AudioListener, for example on the camera. Disable
   `spatial` on the source to ignore listener placement.
3. Add a client Script on the source entity. This example plays one sound
   each time the primary action is pressed.

```lua
function on_init()
    shark.audio.set_volume(0.6)
    shark.audio.set_looping(false)
end

function on_fixed_update()
    if shark.input.action("primary").pressed then
        shark.audio.play()
    end
end
```

4. Check the Play panel or read `scene.physics` status. A short one-shot
   can finish within one tick. Its peak can be positive even when no voice
   remains active. A spatial source with no listener still advances in silence.

## Lua API v1

These calls target the script's own enabled source. They require a client
audio host during initialization, update, fixed update or contact delivery.
Server callbacks, top-level chunks, destruction, stale entities, absent
sources and invalid arguments reject. Scripts cannot pass a path, asset
ID or another entity. They never receive native voice handles.

| Call | Effect |
| --- | --- |
| `shark.audio.play()` | Start at frame zero, restarting an active voice and clearing its pause |
| `shark.audio.pause()` | Hold the cursor of a playing or pending voice |
| `shark.audio.resume()` | Continue a paused voice |
| `shark.audio.stop()` | Cancel a pending start or stop the voice |
| `shark.audio.set_volume(value)` | Set a finite number in [0, 1] before distance attenuation |
| `shark.audio.set_looping(enabled)` | Set a strict boolean for this and subsequent plays |

Pause, resume and stop on an idle source do not start it. Volume and loop
overrides survive completion and stop within the current attachment.
Reload or fresh play starts from the authored settings.

The simulation collects up to 128 commands across a callback batch.
Initialization publishes once. Update, fixed update and contact callbacks
publish together after a successful native step and complete contact delivery.
Explicit body removal can dispatch contacts without advancing time. A callback
failure discards unpublished changes. A post-step failure still reports the
committed tick and consumed contacts. Stop the faulted session.

Commands for each source are applied in order before its next sample. The
mixer receives the final start, transport, gain and loop decisions together.
The [scene audio limits](scene-audio.md) still apply. Stop releases the sink,
voices and sounds before physics and Scene teardown.

## Observations

`protocol.discover` advertises `offline_audio`. The `audio` object on
`scene.physics` start, status and sequenced receipts reflects the latest
completed publication. After stop or in edit mode it is null. Exact retries
return the original observation. Editor shows these same values in Play.
C++ hosts read `RuntimePlay::audio()`. Inactive C++ state is zeroed.

| Field | Meaning |
| --- | --- |
| `frames` | Decimal string, cumulative rendered stereo frames |
| `sources` | Enabled sources in the accepted scene |
| `listener` | Whether a listener was selected |
| `queued` | Pending starts, including voices awaiting first render |
| `playing`, `paused` | Voice counts after the most recent render |
| `peak` | Largest absolute sample across both channels of the latest block, in [0, 1] |

Each successful audio tick renders 800 frames at 48 kHz. Initialization,
blocked or paused polls, status, retries and removal do not render. A
single step renders one block. A multi-step receipt reports the last block's
peak. Pausing the host freezes all cursors and leaves the last observation
in place. A Lua pause affects just that voice. A scene without audio
components uses no mixer and reports zero counts.

## Packaging

[Startup v3](standalone-export.md#scene-audio) carries the complete set of
prepared clips and optional client scripts. A standalone package never
uses the development cache. A failed replacement leaves the current
generation intact. Loose scene launch cannot supply these dependencies.
The [parity fixture](../tests/runtime_play_parity_tests.cpp) compares exact
levels, counts, frame positions, stop and restart using a synthetic WAV.
