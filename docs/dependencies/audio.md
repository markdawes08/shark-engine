# Audio dependencies

Assignment 24a follows the [audio boundary in ADR 0002](../architecture/0002-dependencies.md#audio-import-and-runtime-boundary).
The [dependency lock](../../dependencies.lock.json) pins the commit, archive
size and SHA-256, selected files and hashes, build options and license for
each input. These are the reviewed upstream notices.

| Dependency | Owner | License |
| --- | --- | --- |
| [miniaudio 0.11.26](https://github.com/mackron/miniaudio/blob/877ea4a7c2601c7b0f2a44e83dfac42e6470fea6/LICENSE) | EngineAudio or EngineAudioWasapi | MIT-0 |
| [dr_wav 0.14.6](https://github.com/mackron/dr_libs/blob/35b5c392cc15456736c440a68dbe073178bbffe0/LICENSE) | EngineTools | MIT-0 |
| [libogg 1.3.6](https://github.com/xiph/ogg/blob/be05b13e98b048f0b5a0f5fa8ce514d56db5f822/COPYING) | EngineTools | BSD-3-Clause |
| [libvorbis 1.3.7](https://github.com/xiph/vorbis/blob/0657aee69dec8508a0011f47f3b69d7538e9d262/COPYING) | EngineTools | BSD-3-Clause |

## Build and distribution

[AudioDependencies.cmake](../../cmake/AudioDependencies.cmake) creates
private static dependencies. Core has the engine PCM format. Server-only
builds do not resolve any of these archives.

- Each playback binary uses one build of upstream `miniaudio.c` with matching
  definitions on its private consumers. Both profiles disable decoding,
  encoding, file codecs, generation and the resource manager. EngineAudio
  uses SharkMiniaudio with `MA_NO_DEVICE_IO`. Windows clients use
  EngineAudioWasapi and SharkMiniaudioWasapi with only WASAPI enabled.
  Mixed EngineTools and EngineClient hosts set `SHARK_CLIENT_HOST` to take
  the client profile. CMake rejects conflicting profiles. Runtime packages
  carry `licenses/miniaudio/LICENSE`. See [Windows playback](../audio-output.md).
- `SharkAudioCodecs` compiles the memory-only dr_wav implementation and
  the Xiph libogg, libvorbis and libvorbisfile sources together. libvorbis
  depends on libogg. Its separate encoder library is omitted. The libogg
  type header is configured from the verified template with fixed-width
  integers. EngineTools supplies the input bytes. Keep dr_wav's `LICENSE`
  and both Xiph `COPYING` notices with distributions containing these codecs.
  They are absent from the Runtime dependency graph.

Upstream build scripts, examples and tools never run. The
[population helper](../../tools/audio_dependencies.py) checks bounded
archive inputs and publishes only the reviewed source and license files.
Every configure verifies existing files against the archive and rejects
missing, extra, linked or changed inputs.

UBSan flagged a signed left shift into the sign bit when building the Vorbis
codebook search table. The helper generates a separate `sharedbook.c` under
`shark-audio-patches/`, casting the index to `ogg_uint32_t` before shifting.
The lock checks the pristine source and patched output independently.
Only that translation unit uses a patched copy. Sanitizers stay enabled.

## Offline configuration

Use `-DSHARK_AUDIO_ARCHIVES=<absolute-directory>` with filenames
`<lock-key>-<commit>.tar.gz`. The keys are `miniaudio` for Client or Tools and
`dr_wav`, `libogg`, `libvorbis` for Tools. Supply just the enabled owners'
archives. Without an explicit directory, configuration looks for a complete
set in `out/dependency-cache/`, then uses `shark-dependency-archives/`
under the build. Only the latter can fetch missing locked inputs, and
`FETCHCONTENT_FULLY_DISCONNECTED=ON` prevents that fallback from downloading.
Ordinary tests use previously verified inputs.
