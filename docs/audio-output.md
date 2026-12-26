# Windows audio output

Windows Editor Play and packaged Runtime use the current default playback
device. An audio scene starts output on its first completed tick. Static
scenes, package inspection, the terminal protocol and Server never open a
device. [Offline observations](audio-play.md) work with or without speakers.

## Host integration

Keep one [AudioOutput](../engine/client/include/shark/client/audio_output.hpp)
per active session on the creating thread. Pass its address to
`RuntimePlay::open` or the Editor project owner. Both default to null for
offline use. Keep it alive through session destruction. Call `service()`
each host frame, even while paused, and report its optional diagnostic.
A replacement can prepare beside the running session. Stop the old session
before stepping the replacement. A rejected candidate never submitted a
block and cannot reset the current stream.

Each successful audio tick submits its 800 interleaved stereo frames once.
Pause stops further submissions. Already queued sound may finish. Stop
discards pending samples, joins the callback and releases the device. An
independent client mixer, including [combat audio](combat-audio.md), can
send its own completed blocks to a separate output with the same contract.
The queue preserves order and performs no additional mixing.

## Queue and recovery

- `submit` copies 1 to 2,048 frames at 48 kHz with finite float samples in
  [-1, 1]. The 8,192-frame queue accepts whole blocks. Invalid blocks,
  overflow and submissions during outages are dropped. The simulation
  never waits for free space.
- The sole device callback copies available frames and pads the rest with
  silence. It cannot access a Scene, source asset, file, voice, log or Lua VM.
  It allocates no memory. The producer publishes samples before advancing
  the write position. The callback releases space after copying.
- The host selects the default WASAPI playback ID in shared mode and checks
  it once per second of host service. A change retires the old stream and
  opens the new default. Missing devices, start failures, stopped streams
  and a full interval without callback progress produce one diagnostic per
  outage. The owner retries at one-second intervals until reset or success.
  Recovery plays fresh samples only. No system device or volume is changed.
- `stats()` reports current endpoint, activity and queue depth. Generation
  counts successful starts. Cumulative counters survive reset. Played frames
  count queued PCM copied to callbacks, including quiet PCM. Nonzero frames
  have signal on either channel. Silence frames count extra padding, including
  startup. Dropped frames include discarded backlog. These observations are
  approximate while callbacks are running and never enter gameplay receipts.

## Check the endpoint

The [automated tests](../tests/client_audio_output_tests.cpp) simulate device
faults without touching hardware. Build the separate
[Windows probe](../tests/audio_device_smoke.cpp) from the project root.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools/windows_dev.ps1 cmake --build --preset windows-debug --target AudioDeviceSmoke
.\build\windows-debug\bin\AudioDeviceSmoke.exe --silent
```

The probe starts twice, drains 60,000 then 4,800 mixer frames and checks
for drops and clean shutdown. Allow 15 seconds for the process.

Audible checks are paused under
[BL-24F-AUDIO-01](backlog.md#deferred-items). After explicit resumption
with a listener ready, substitute `--tone` for a single 300 ms, 440 Hz diagnostic
at 2% peak with short fades. The second start is silent. Record whether
the listener heard the tone separately from the endpoint and counters.
Neither mode records audio. See [ADR 0089](architecture/0089-audio-output.md).
