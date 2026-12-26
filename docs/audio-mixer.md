# Offline audio mixer

[AudioMixer](../engine/audio/include/shark/client/audio_mixer.hpp) renders
client sound into a caller-owned span. It needs no endpoint or elapsed-time
input. The [behavior tests](../tests/client_audio_mixer_tests.cpp) show the
public calls and exact expected samples.

## Playing a sound

1. Use `AudioSound::load` on a [prepared clip](audio-clips.md). Keep the
   resulting shared sound to play it again. Source bytes can be released.
2. Create an `AudioMixer` on the controlling thread. Call `play` with the
   sound and optional `AudioPlayback`. The default is one pass at unity
   gain. The returned handle identifies the mixer, slot and generation.
   It is valid only in this process and mixer.
3. Call `render` with space for 1 through 2,048 stereo frames. Each frame
   is two floats, left then right, at 48,000 Hz. Rendering replaces the
   entire span, including silence after a sound ends. Offline callers can
   issue commands between blocks.
4. Inspect `status` and call `collect` on the owner to release terminal
   voices. Stop and join the host's callback source before destruction.

## Commands and observations

| Operation | Result |
| --- | --- |
| `play` | Reserves one of 32 slots. Starts at source frame zero. Each voice retains its sound and has a private cursor. |
| `pause` and `resume` | Freeze or continue the cursor, including fractional position. Repeating the same setting is harmless. |
| `set_volume` | Accepts finite linear gain from 0 to 1. Muting still advances playback. |
| `set_looping` | Wrap at the exclusive loop end, or repeat the full clip. Enabling past or at a custom end returns to the exact loop start. Disabling continues from the current position into the tail. |
| `stop` | Closes the handle to further control immediately. The consumer retires it at the next command boundary unless it finishes first. |
| `stop_all` | One FIFO command covers every earlier start, including queued and paused voices. Later starts survive. |
| `status` | Returns the most recent observation for one voice, its next whole source frame rounded down, gain, loop setting and the owner's stop request. |
| `collect` | Releases all stopped, naturally finished and faulted voices. Returns the released count. |
| `close` | Discards pending work, releases all buffers and permanently closes the mixer. Safe to repeat when idle. If rendering is active, returns a conflict for the owner to retry. |

Only `render` may run outside the creating thread. Successful command
submission means admission. A newly reserved voice reports `queued` with
its initial settings until the consumer publishes an observation. Each
block takes one snapshot of up to 128 commands and applies them in order
before mixing. Commands published later wait for the next block. A control
can race the end of a one-shot. It cannot revive that voice or affect a
replacement. Observations across several slots may come from different
blocks.

When the ring is full, a rejected command has no effect. Render a block
before retrying offline. When all voices are occupied, a new play rejects
without stealing one. A terminal slot may be reused by the next play.
Collection, reuse or close invalidates the old handle. Queued stops still
occupy slots until consumed. Close can release even a full queue when idle.

## Rendering

Mono feeds both channels. Stereo preserves left and right. Each output
frame advances the source by its sample rate divided by 48,000, retaining
the integer remainder between blocks. Linear interpolation uses the real
next sample, including across a loop seam. A one-shot holds its final
sample up to the end of that frame. Each miniaudio buffer supplies at most
two contiguous reads per block. Small loops expand from one period in
preallocated scratch. Mix voices in slot order and clamp the final sum
once to [-1, 1].

`render` is nonthrowing. An empty, odd or oversized span returns
`invalid_block` without writes or progress. A valid call during another
render or exclusive close returns `busy` and silence. A closed mixer
returns `closed` and silence. Use distinct output storage for each caller.
A failed buffer read retires the affected voice as `faulted` and returns
`voice_fault`, preserving the other voices' output.

The consumer uses fixed storage and lock-free atomics. It borrows a cursor
only between start and terminal publication. It never acquires or releases
a shared asset reference, logs, opens a file, calls a script or touches a
Scene. [ADR 0085](architecture/0085-offline-audio-mixer.md) records the
ownership decision. See [scene audio](scene-audio.md) for spatial playback and
[Windows output](audio-output.md) for delivery of completed blocks.
