# 24a. Audio clips

2026-12-25. Started on clean `main` at `adb736d` after [23f](23f-input-hud-acceptance.md).
[24a](../roadmap/audio-plan.md) implements import and device-free reads.
Full REQ-24 stays NOT_RUN.

## Delivered

- Editor Assets and SharkAuthor discover `shark.audio` v1 through the same
  project owner. Import one bounded WAV or Ogg Vorbis stream, preserve
  channels and rate, and validate optional loop points in source frames.
  A failed job leaves the last valid cache entry intact.
- Core checks the [PCM envelope](../audio-clips.md) before publishing or
  loading a clip. EngineClient owns the samples behind each miniaudio
  cursor. One-shot and repeating reads work without an endpoint.
- [ADR 0084](../architecture/0084-audio-clips.md) and the
  [dependency lock](../dependencies/audio.md) separate client PCM from Tools
  decoders. Protected Runtime packages carry miniaudio's notice. Server
  requires no audio archive. Existing ignore rules cover generated inputs,
  builds, evidence and the local roadmap. The small synthetic Vorbis test
  asset, provenance and license remain versioned inputs.

## Selected verification

Local logs and JUnit are under `out/24a-work/`. These are selected checks.

- Windows Debug built the affected tests, Editor and SharkAuthor. After
  inventory, `ctest --preset windows-debug` passed all five selected cases
  in 27.51 s (`behavior.xml`). The selection was `shark.client.audio-buffer`,
  `shark.tools.audio-asset`, `shark.tools.asset-import`, `shark.editor.assets`
  and `shark.tools.authoring-import-process`. The terminal case imports,
  reopens, checks a fresh key and rejects a truncated replacement.
- WSL `linux-asan-ubsan` passed the same five cases. The client cursor
  passed in `wsl/tests.xml`. The other four passed in `wsl-final/tests.xml`
  in 19.05 s with leak detection and halt on error. The first Vorbis run
  found a null offset in libogg's first page search. Supplying the validated
  first page to Vorbisfile fixed that. The next run (`wsl-vorbis/`) found
  a signed shift in libvorbis. The build verifies a separate unsigned-shift
  fix against the lock. The non-halting diagnostic run was excluded.
- Release `server-only` and `runtime-only` built successfully. Rechecked
  both generated graphs with `cmake/CheckRuntimeBoundary.cmake` after the
  last path restriction. An initial package attempt correctly rejected a
  stale Runtime build. After rebuild, package construction and inspection
  verified 39 files, the locked miniaudio license and no Tools codec notices
  (`package-final.log`, manifest SHA-256
  `b7b546cd71525e452fb34d868ffa4a660124dd70f1b46b8cba314f17e0fe7302`).
- Windows `shark.boundary`, graphics and source-document dependency checks
  passed. Three tooling checks timed out in parallel (`dependencies.xml`).
  Runtime packaging passed alone in 27.99 s. Two Windows CTest timeouts
  remain in `serial.xml`. Server closure hit 30 s but all 53 cases passed
  directly in 49.49 s (`closure-direct.log`). Storage dependencies hit
  240 s after four passes. The last Server SQLite case passed separately
  with the same configured arguments in 105.97 s (`storage-remaining.log`).
  Both whole CTest entries passed in WSL in 3.41 s and 78.21 s
  (`wsl-closure/tests.xml`, `wsl-storage/tests.xml`). No limits changed.

## Next

24b adds the offline mixer. Share immutable PCM between voices, keep cursors
independent, define command and voice limits, and verify stop, pause, loop,
gain, sample-rate conversion and cleanup. Avoid callback allocation, file
access and Scene mutation. Scene attachment, script playback, exported
clip references, replicated events, device output and FeatureWorld follow
later. No endpoint, native UI, GPU or deployed playback was exercised here.
Manual UI testing stays paused.
