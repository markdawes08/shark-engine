# Scene audio

[AudioSource and AudioListener](../engine/core/include/shark/audio_components.hpp)
store settings on Scene entities. [SceneAudio](../engine/client/include/shark/client/scene_audio.hpp)
applies them to one client [offline mixer](audio-mixer.md). Authoring,
serialization and spawning never open a device or start a voice.

## Authoring

Source scenes and prefabs use optional `shark.audio_source` and
`shark.audio_listener` objects with `schema_version` 1. Terminal commands use
the following fields without that version. Each setter replaces the whole
component. Omitted options take their defaults.

| Source field | Property ID | Default and meaning |
| --- | --- | --- |
| `clip` | 26 | Required audio asset UUIDv4 |
| `volume` | 27 | 1, finite in [0, 1] |
| `looping` | 28 | false, use the clip loop when enabled |
| `spatial` | 29 | true, apply distance gain |
| `min_distance` | 30 | 1 meter, full volume through this distance |
| `max_distance` | 31 | 50 meters, silence at and beyond this distance |
| `enabled` | 32 | true, include this source in playback |
| `play_on_start` | 33 | false, start automatically on attachment when true |

The two distances must be finite and satisfy `0 <= min < max <= 1000000`,
including for nonspatial sources. A listener has only `enabled` (property 34,
default true). Each entity may have either or both components.

Editor Inspector Apply and terminal `scene.mutate` use the same retained
commands, validation, revision and history. Use `set_audio_source` with
`audio_source`, or `set_audio_listener` with `audio_listener`. Pass null to
remove. Create and query accept the same two field names. A component
reference alone does not establish that a clip is installed.

Prepared scene v5 extends v4 after each entity's Script data. A presence
byte introduces the optional source in property order above. A second
presence byte introduces the optional listener. IDs use the existing binary
representation, numbers use f64 and flags use checked bytes. Writers select
v5 only when at least one component is present, including disabled settings.
Scenes without audio retain their v1 through v4 encodings. Runtime prefab
templates preserve both values. The static world cell profile rejects them.

## Client update

Create one owner for a Scene incarnation. On the creating thread call
`update` with the exact Scene revision, at most 32 distinct asset IDs bound
to non-null prepared sounds, the current render origin and optional start
handles. Every enabled source needs a binding. The scan visits at most
65,536 slots. It accepts at most 32 enabled sources and one enabled listener.
Disabled components consume no playback slots. A listener conflict, stale
handle, missing asset, invalid origin or full command queue leaves the last
accepted frame and queued work intact. Submit a fresh update after fixing
the cause. The borrowed `frame()` view lasts until the next successful update
or close. Use `status` for a voice's latest consumer observation.

Use the composed world translation of each spatial source and listener.
Subtract the same scene-local render offset in double precision and check
each relative axis against 65,536 meters. An optional world anchor identifies
the scene origin and must represent the translated positions. Replica scenes
require an anchor in their world. Server simulation scenes are ineligible.
Retain anchor presence and world identity. Changing the offset or anchor
requires a newer nonzero origin generation. Rebasing preserves voice identity.

For Euclidean distance `d` in meters, both channels receive
`volume * clamp((max_distance - d) / (max_distance - min_distance), 0, 1)`.
Without a listener the spatial gain is zero. Silent voices still advance.
Nonspatial voices use the specified volume regardless of listener position.
This profile has no panning, Doppler or occlusion.

## Lifetime

A new enabled entity generation or clip ID attaches once. Re-enabling after
an observed disable attaches again. Natural completion does not repeat
`play_on_start`. An explicit start must name a unique enabled source with
no active voice. An active voice retains its original sound until retirement,
even if the host replaces the binding for that ID.

Submit another update after removal, disable or destruction. The next render
consumes stops. Subsequent updates reclaim completed buffers. If all slots
are still occupied during replacement, the new source reports `pending_start`
until a render and another update free a slot. A single queue publication
covers all commands for an accepted frame. The consumer sees no Scene,
asset lookup, file access or script execution. Stop the consumer and close
the owner on unload. Close drops queued work and releases retained sounds.

24c provides explicit offline host calls. Loose launch, package loading and
client export reject audio components until [24d](roadmap/audio-plan.md)
provides the clip closure and play integration. Endpoint output follows in 24f.
