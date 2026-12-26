#pragma once

#include <shark/client/input.hpp>
#include <shark/net/combat.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>

namespace shark::wayfarer::detail {
struct MoveDirection {
    std::int16_t x;
    std::int16_t z;
    bool operator==(const MoveDirection&) const = default;
};

// UI focus suppresses movement only. The caller still pumps transport,
// handles replies and renders on every iteration.
inline MoveDirection movement_direction(const client::InputSnapshot& input, bool ui_capture) {
    if (!input.focused || ui_capture)
        return {0, 0};
    const int x = static_cast<int>(input.key(client::Key::d).held) -
                  static_cast<int>(input.key(client::Key::a).held);
    const int z = static_cast<int>(input.key(client::Key::s).held) -
                  static_cast<int>(input.key(client::Key::w).held);
    const int unit = x && z ? 707 : 1000;
    return {static_cast<std::int16_t>(x * unit), static_cast<std::int16_t>(z * unit)};
}

inline bool advance_target(const client::InputSnapshot& input, bool ui_capture) {
    return input.focused && !ui_capture && input.key(client::Key::tab).pressed;
}

inline std::optional<net::CombatTargetId>
next_target(std::span<const net::CombatTargetState> targets,
            std::optional<net::CombatTargetId> selected) {
    if (targets.empty())
        return {};
    const auto current = selected
                             ? std::ranges::find(targets, *selected, &net::CombatTargetState::id)
                             : targets.end();
    if (current == targets.end() || current + 1 == targets.end())
        return targets.front().id;
    return (current + 1)->id;
}
} // namespace shark::wayfarer::detail
