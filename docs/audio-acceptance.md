# FeatureWorld audio

The [beacon project](../assets/FeatureWorld/Audio/Audio.sharkproject)
pairs a looping spatial source with a [Lua reply](../assets/FeatureWorld/Audio/scripts/beacon.lua).
Both use one [original impact sound](../assets/FeatureWorld/Audio/assets/beacon.wav).
The [scene](../assets/FeatureWorld/Audio/scenes/Audio.sharkscene) places the
beacon five meters in front of the camera. The listener is on the camera.
The reply is local and ignores distance.

**Audible and manual UI checks are paused.** Keep verification on the
silent path until each pause is explicitly lifted. See the
[backlog](backlog.md#deferred-items) for the separate device and UI results.

## Prepare and check a copy silently

Build SharkAuthor and SceneRunner in [Windows Debug](building.md). From the
checkout run the [example](../examples/featureworld_audio.py) with a fresh
output path. It copies only the saved project inputs, imports the WAV for
the development client, starts play through the public terminal protocol,
steps 33 ticks and releases the project. No audio device is created.

```powershell
.tools\venv\Scripts\python.exe -B examples/featureworld_audio.py --author build/windows-debug/bin/SharkAuthor.exe --output out/beacon
```

The JSON result includes the project path, camera, clip ID, cache key and
audio observations. The saved copy includes the imported cache for the
next owner. Repeat with a new directory. The four-entity
[baseline](featureworld.md) and all authored example files stay unchanged.

| Completed tick | Input tap | Playing | Paused | Expected peak |
| --- | --- | --- | --- | --- |
| 1 | None | 1 | 0 | 12904 / 131072 |
| 30 | primary | 2 | 0 | 12904 / 65536 |
| 31 | jump | 1 | 1 | 0 |
| 32 | jump | 2 | 0 | 10526 / 65536 |
| 33 | interact | 1 | 0 | 0 |

The mono PCM16 clip is a synthesized metal impact followed by a quiet tail,
48,000 frames at 48 kHz. The first two 800-frame blocks peak at 12904 and
10526 before normalization. The beacon uses volume 0.5. Its 1 to 9 meter
falloff halves the level at 5 meters. The reply plays at 0.5 during the
quiet tail. Resume continues at the second block. A playing voice can be
silent. The next beacon pulse starts at tick 61.

## Connected checks

- `featureworld.audio-spatial` moves a parent in a prepared copy of the
  baseline and checks stereo gain, silence, loop position and final release
  of the sound. `featureworld.script-audio` checks all six controls against
  exact samples and voice state. Both run in the [CPU suite](featureworld.md).
- [Editor and Runtime parity](../tests/runtime_play_parity_tests.cpp) uses
  the saved beacon project in scratch storage. It checks the imported clip,
  one shared package dependency, 61 matching stereo blocks twice, fresh
  playback and output release on explicit stop and live scene unload.
- For a [standalone export](standalone-export.md), use the prepared copy,
  the camera from the JSON report, `--content-target development`,
  `--sidecar assets/beacon.wav.sharkasset` and
  `--content-notice MIT=assets/FeatureWorld/Audio/LICENSE` from the checkout.
  The script sidecar is read alongside the referenced Lua file. Check startup
  v3, one PCM payload, the script bundle, both attributions and the
  [license](../assets/FeatureWorld/Audio/LICENSE). Relocated CPU inspection
  validates the package without rendering or playing sound.

## Listening check after resumption

First resolve [the Windows endpoint check](audio-output.md#check-the-endpoint).
Once both pauses are lifted, open the prepared copy in Editor, refresh
the WAV sidecar and start Play with the Listener camera and development
target. Focus play. Listen for one pulse per second. During the quiet
part of a cycle, left click to start or restart the louder response.
Space toggles the response pause. E stops just the response. Stop the
session while both are active, confirm silence and restart. Only the
beacon should start automatically. Repeat in the relocated Runtime,
including a scene reload. Record actual device, controls, shutdown and
what was heard in each host. Keep CPU observations separate.
