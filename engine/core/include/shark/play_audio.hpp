#pragma once

#include "shark/error.hpp"
#include "shark/scene_identity.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>

namespace shark {

class Scene;

inline constexpr std::size_t play_audio_maximum_commands = 128;
enum class PlayAudioAction { play, pause, resume, stop, set_volume, set_looping };

// Local presentation commands. A Lua script can address only its own enabled
// source. Looping uses 0 or 1, volume uses [0, 1], other actions ignore value.
struct PlayAudioCommand {
    EntityHandle entity;
    PlayAudioAction action;
    double value{};
    bool operator==(const PlayAudioCommand&) const = default;
};

// Presentation observations only. No device, clip or mixer handles cross hosts.
struct PlayAudioStats {
    std::uint64_t frames{};
    std::uint32_t sources{}, queued{}, playing{}, paused{};
    float peak{};
    bool listener{};
    bool operator==(const PlayAudioStats&) const = default;
};

// Called synchronously on the simulation owner thread, outside Lua. Both
// inputs are borrowed for this call only. Publish the complete batch or fail.
// Advance one tick only after a full step, never on init or body removal.
using PlayAudioSink =
    std::function<Result<void>(const Scene&, std::span<const PlayAudioCommand>, bool advance)>;

} // namespace shark
