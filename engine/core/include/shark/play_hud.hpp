#pragma once

#include <cstdint>
#include <optional>

namespace shark {

// A client script's display values. Flags request labels only and never
// pause a scheduler, restart a session or decide a gameplay outcome.
struct PlayHud {
    std::optional<std::int32_t> score{};
    bool paused{};
    bool game_over{};
    bool restart{};
    bool operator==(const PlayHud&) const = default;
};

} // namespace shark
