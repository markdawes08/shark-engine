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

inline constexpr std::array default_play_bindings{
    ActionBinding{"move.forward", Key::w},       ActionBinding{"move.backward", Key::s},
    ActionBinding{"move.left", Key::a},          ActionBinding{"move.right", Key::d},
    ActionBinding{"jump", Key::space},           ActionBinding{"interact", Key::e},
    ActionBinding{"primary", MouseButton::left}, ActionBinding{"restart", Key::r}};

// Use either fixed-tick resolution or capture sampling per owner. A control
// belongs to at most one action. Several controls may share an action.
class ActionBindings final {
  public:
    [[nodiscard]] static Result<ActionBindings> create(std::span<const std::string_view> names,
                                                       std::span<const ActionBinding> bindings,
                                                       std::uint64_t first_tick = 0);

    // Start either a capture or a fixed map. Suppress controls held on
    // focus entry or scene replacement until a fresh press.
    [[nodiscard]] static Result<ActionBindings> for_play(const InputSnapshot& entry = {});

    // Atomic full replacement between ticks. Changed controls already down
    // stay suppressed until released. An empty table unbinds everything.
    [[nodiscard]] Result<void> rebind(std::span<const ActionBinding> bindings);
    [[nodiscard]] std::optional<std::string_view> action_for(ActionControl control) const& noexcept;
    std::optional<std::string_view> action_for(ActionControl) const&& = delete;
    // For externally scheduled play. Names borrow this map until the call
    // to the retained input owner. No simulation clock advances here.
    [[nodiscard]] Result<std::vector<ActionEvent>> sample(const InputSnapshot& input) &;
    [[nodiscard]] Result<ActionFrame> resolve(std::uint64_t tick, const InputSnapshot& input);

  private:
    static constexpr std::size_t controls = key_count + mouse_button_count;
    explicit ActionBindings(InputActions actions);
    std::size_t collect(const InputSnapshot& input, std::span<ActionEvent> events);
    enum class Mode { initial, capture, fixed };
    Mode mode_{Mode::initial};
    std::bitset<maximum_input_actions> active_{};
    InputActions actions_;
    std::array<std::size_t, controls> mapping_{};
    std::bitset<controls> down_{};
    std::bitset<controls> suppressed_{};
};

} // namespace shark::client
