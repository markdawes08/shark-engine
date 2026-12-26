# Assignment 24. Audio components and script control

Start with [offline play](play-mode-plan.md), the [asset cache](../asset-import-cache.md)
and [REQ-24](../coverage/requirements.json). Use one client playback model for
Editor play, terminal automation and Runtime. Keep sound presentation local
under the [MMORPG plan](mmorpg-plan.md).

| Checkpoint | Scope and evidence |
| --- | --- |
| [24a](../handoffs/24a-audio-clips.md) | Import bounded WAV and Ogg Vorbis clips in Tools. Check prepared PCM, loops, cache replacement and device-free miniaudio reads. Keep source codecs out of Runtime and audio libraries out of Server. |
| [24b](../handoffs/24b-offline-audio-mixer.md) | [Offline mixer](../audio-mixer.md) with 32 voices and a 128-command queue. Playback controls, rate conversion, queue pressure, stale handles and cleanup passed on Windows and WSL. |
| [24c](../handoffs/24c-scene-audio.md) | [Scene audio](../scene-audio.md) settings, round trips, listener selection, 3D distance gain, removal and teardown passed offline checks. Interactive Inspector checks are deferred under BL-24C-UI-01. |
| [24d](../handoffs/24d-offline-audio-play.md) | [Offline play](../audio-play.md) shares Lua controls, observations and client clip resolution across Editor, terminal and Runtime. Startup v3 packages PCM and attribution. Native panel checks remain deferred under BL-24D-UI-01. |
| [24e](../handoffs/24e-combat-audio.md) | [Combat audio](../combat-audio.md) plays committed hits and interactions once. Offline checks cover late and duplicate replies, prediction correction, reconnect, saturation and region handoff. Server remains authoritative and device-free. |
| [24f](../handoffs/24f-audio-output.md) | [Windows output](../audio-output.md) connects Editor and Runtime to WASAPI. Silent startup, drain and restart passed. Missing, changed and stalled endpoints passed simulated checks. The repeat tone was unheard. Audible checks are paused under [BL-24F-AUDIO-01](../backlog.md#deferred-items). |
| [24g](../handoffs/24g-audio-acceptance.md) | [FeatureWorld beacon](../audio-acceptance.md). Automated checks cover spatial playback, script control, repeated play, active unload, export and relocation. Editor and Runtime listening remain NOT_RUN under [BL-24G-AUDIO-01](../backlog.md#deferred-items). |

Prepare resources and submit bounded commands outside the callback. The
callback must never wait on file I/O, allocate voices, enter Lua or mutate
the Scene. Keep offline observations available even when sound output is
unavailable. Follow the [human and terminal plan](human-agent-plan.md).
Manual UI and audible testing remain paused. Full REQ-24 stays NOT_RUN
until the [remaining checks](../backlog.md#deferred-items) pass. M07 follows
in [manifest order](../coverage/requirements.json).
