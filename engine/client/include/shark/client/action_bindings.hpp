#pragma once

#include "shark/client/input.hpp"
#include "shark/input_actions.hpp"

#include <bitset>
#include <variant>

namespace shark::client {

using ActionControl = std::variant<Key, MouseButton>;
struct ActionBinding {
    std::string_view action;
    ActionControl control;
};

// Resolve one consumed tick snapshot, not each render iteration. A control
// belongs to at most one action. Several controls may share an action.
class ActionBindings final {
  public:
    [[nodiscard]] static Result<ActionBindings> create(std::span<const std::string_view> names,
                                                       std::span<const ActionBinding> bindings,
                                                       std::uint64_t first_tick = 0);

    // Atomic full replacement between ticks. Changed controls already down
    // stay suppressed until released. An empty table unbinds everything.
    [[nodiscard]] Result<void> rebind(std::span<const ActionBinding> bindings);
    [[nodiscard]] std::optional<std::string_view> action_for(ActionControl control) const& noexcept;
    std::optional<std::string_view> action_for(ActionControl) const&& = delete;
    [[nodiscard]] Result<ActionFrame> resolve(std::uint64_t tick, const InputSnapshot& input);

  private:
    static constexpr std::size_t controls = key_count + mouse_button_count;
    explicit ActionBindings(InputActions actions);
    InputActions actions_;
    std::array<std::size_t, controls> mapping_{};
    std::bitset<controls> down_{};
    std::bitset<controls> suppressed_{};
};

} // namespace shark::client
