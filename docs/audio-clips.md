# Audio clips

Assignment 24a adds a client asset importer and an in-memory reader.
[ADR 0084](architecture/0084-audio-clips.md) explains the split between
Tools, Core and Client. No audio device or scene component is needed.

## Import a clip

Place a source in the project's assets directory, for example
`assets/impact.wav`. In the Editor Assets panel or through
[terminal authoring](authoring-protocol.md), use its ordinary
[metadata sidecar](asset-identity.md), `assets/impact.wav.sharkasset`.
Keep the project ID, stable asset ID, origin and license. Use these fields
for a looping clip.

```json
{
  "kind": "audio",
  "importer": "shark.audio",
  "audience": "client",
  "dependencies": [],
  "settings": {"loop": {"begin_frame": 512, "end_frame": 1536}}
}
```

Use `"settings": {}` for no custom loop. Endpoints are unsigned integers in
source **frames**. The interval includes frame 512 through frame 1535 in
both channels. Require `0 <= begin_frame < end_frame <= frames`. No other
settings are accepted. An embedded loop tag has no effect.

1. Discover `shark.audio` v1 with `asset.importers`. Use `asset.metadata.write`
   with the exact sidecar revision, or null for creation.
2. Refresh the complete sidecar inventory with `asset.catalog.refresh`.
   Query `asset.cache.query` for the client target and submit
   `asset.jobs.submit` using the current catalog and cache revisions.
3. Observe `asset.jobs.list`, publish through `asset.jobs.drain`, then
   acknowledge the terminal result with `asset.jobs.take`. Inspect the
   resulting key with `asset.cache.inspect`. A corrupt replacement cannot
   displace the [last valid artifact](asset-import-cache.md).

## Supported source files

Read at most 1 MiB from one file. Identify the container from its bytes.
Keep mono or left/right stereo at 8,000 through 48,000 Hz, with at least
one complete frame and at most 480,000 scalar samples. No downmix or rate
conversion occurs during import.

- **WAV** accepts little-endian RIFF/WAVE PCM at 8, 16, 24 or 32 bits, or
  finite 32-bit IEEE float in [-1, 1]. Require one 16-byte format chunk
  (18 with a zero extension length is also valid) followed by one data
  chunk. Check declared lengths, padding, stride and byte rate. An optional
  four-byte fact count must agree. Skip unrelated chunks within a total
  limit of 256. Compressed and extensible formats are outside this profile.
- **Ogg Vorbis** accepts a single complete stream with consecutive,
  checksum-valid pages and audio beginning on a fresh page after the three
  headers. Check zero-based block positions and exact decoded length
  against the final granule. Reject holes, chains, multiplexing and
  truncation. Clamp finite reconstruction overshoot to [-1, 1]. Allow
  4,096 pages, 16,384 packets and 65,536 bytes per packet. Each codebook
  has at most 8,192 entries and 16 dimensions. The sum of entries times
  dimensions across all books is at most 262,144.

These limits bound supported inputs and PCM output. The native decoders
also use temporary allocations. See [audio dependencies](dependencies/audio.md)
for pinned sources and the checked Vorbis fix.

## Prepared format and ownership

Core's `prepare_audio_clip` and `load_audio_clip` check the same constraints.
The prepared envelope uses little-endian integers and IEEE binary32 values.

| Offset in bytes | Contents |
| --- | --- |
| 0 | Eight ASCII bytes `SHARKPCM` |
| 8 | Unsigned 32-bit version 1 |
| 12 | 32-byte SHA-256 of the body starting at offset 44 |
| 44 | Five unsigned 32-bit fields in order, sample rate, channels, frame count, loop begin and exclusive loop end. Two zeroes mean no loop. |
| 64 | Exactly `frames * channels` interleaved finite float samples in [-1, 1] |

The largest artifact payload is 1,920,064 bytes. Check size and counts
before allocating the sample vector. Cache validation also checks that
the normalized loop matches the settings digest. Reimport an incompatible
clip from source.

Client's private `AudioBuffer` retains the immutable `AudioSound` and releases
its miniaudio cursor before dropping the shared reference. A read requests whole frames and reports how many
were copied. A one-shot read ignores loop markers and may end short.
Repeating starts at frame zero and wraps at the exclusive loop end, or
repeats the entire clip when no interval is specified. Each open has its
own cursor. The [offline mixer](audio-mixer.md) shares these sounds between voices.
