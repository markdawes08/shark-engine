#include "shark/client/action_bindings.hpp"

#include <algorithm>
#include <utility>

namespace shark::client {
namespace {
constexpr auto unbound = maximum_input_actions;

std::optional<std::size_t> index_of(ActionControl control) noexcept {
    if (const auto* key = std::get_if<Key>(&control); key && valid(*key))
        return static_cast<std::size_t>(*key) - 1;
    if (const auto* button = std::get_if<MouseButton>(&control); button && valid(*button))
        return key_count + static_cast<std::size_t>(*button) - 1;
    return {};
}

Error rejected(const char* message) {
    return {ErrorCode::invalid_configuration, message, {.operation = "input.bindings"}};
}

struct Aggregate {
    bool held{};
    bool pressed{};
    bool repeated{};
    bool had_binding{};
    bool continuous{};
    bool repressed{};
};
} // namespace

ActionBindings::ActionBindings(InputActions actions) : actions_(std::move(actions)) {
    mapping_.fill(unbound);
}

Result<ActionBindings> ActionBindings::create(std::span<const std::string_view> names,
                                              std::span<const ActionBinding> bindings,
                                              std::uint64_t first_tick) {
    auto actions = InputActions::create(names, first_tick);
    if (!actions)
        return actions.error();
    ActionBindings result{std::move(actions).value()};
    if (auto bound = result.rebind(bindings); !bound)
        return bound.error();
    return result;
}

Result<ActionBindings> ActionBindings::for_play(const InputSnapshot& entry) {
    auto map = create(default_play_actions, {});
    if (!map)
        return map.error();
    // Observe levels while unbound so rebind suppresses controls already down.
    std::array<ActionEvent, maximum_action_events> unused{};
    map.value().collect(entry, unused);
    if (auto bound = map.value().rebind(default_play_bindings); !bound)
        return bound.error();
    return map;
}

Result<void> ActionBindings::rebind(std::span<const ActionBinding> bindings) {
    const auto names = actions_.names();
    if (names.empty() || bindings.size() > controls)
        return rejected("Invalid binding table size or catalog");
    decltype(mapping_) candidate;
    candidate.fill(unbound);
    for (const auto& binding : bindings) {
        const auto i = index_of(binding.control);
        if (!i || candidate[*i] != unbound)
            return rejected("Invalid or duplicate physical control");
        const auto found = std::lower_bound(names.begin(), names.end(), binding.action);
        if (found == names.end() || *found != binding.action)
            return rejected("Binding needs a declared action name");
        candidate[*i] = static_cast<std::size_t>(found - names.begin());
    }
    for (std::size_t i = 0; i < controls; ++i)
        if (candidate[i] != mapping_[i] && down_[i])
            suppressed_.set(i);
    mapping_ = candidate;
    return {};
}

std::optional<std::string_view> ActionBindings::action_for(ActionControl control) const& noexcept {
    const auto i = index_of(control);
    const auto names = actions_.names();
    if (!i || mapping_[*i] >= names.size())
        return {};
    return names[mapping_[*i]];
}

std::size_t ActionBindings::collect(const InputSnapshot& input, std::span<ActionEvent> events) {
    std::array<Aggregate, maximum_input_actions> aggregate{};
    auto blocked = suppressed_;
    auto down = down_;
    for (std::size_t i = 0; i < controls; ++i) {
        const auto button = i < key_count ? input.keys[i] : input.mouse_buttons[i - key_count];
        down[i] = input.focused && button.held;
        if (blocked[i]) {
            if (!down[i] || button.released || input.focus_lost)
                blocked.reset(i);
            if (blocked[i] || !button.pressed)
                continue;
        }
        if (!input.focused || mapping_[i] == unbound)
            continue;
        auto& group = aggregate[mapping_[i]];
        group.held |= button.held;
        group.pressed |= button.pressed;
        group.repeated |= button.repeated;
        if (down_[i] && !suppressed_[i]) {
            group.had_binding = true;
            group.continuous |= button.held && !button.released;
            group.repressed |= button.released && button.pressed;
        }
    }

    // Raw snapshots summarize an interval. Changing from one alternative
    // control to another has no known ordering, so keep the action held.
    std::size_t count = 0;
    const auto names = actions_.names();
    for (std::size_t i = 0; i < names.size(); ++i) {
        const auto& group = aggregate[i];
        const auto emit = [&](ActionEdge edge) { events[count++] = {names[i], edge}; };
        bool active = active_[i];
        if (active &&
            (input.focus_lost || !group.had_binding || (group.repressed && !group.continuous))) {
            emit(ActionEdge::release);
            active = false;
        }
        if (!active && (group.pressed || group.held || group.repeated)) {
            emit(group.pressed ? ActionEdge::press : ActionEdge::hold);
            active = true;
        }
        if (group.repeated)
            emit(ActionEdge::repeat);
        if (active && !group.held)
            emit(ActionEdge::release);
        active_[i] = group.held;
    }
    down_ = down;
    suppressed_ = blocked;
    return count;
}

Result<ActionFrame> ActionBindings::resolve(std::uint64_t tick, const InputSnapshot& input) {
    if (mode_ == Mode::capture)
        return rejected("Capture maps feed an external tick owner");
    auto candidate = *this;
    std::array<ActionEvent, maximum_action_events> events{};
    const auto count = candidate.collect(input, events);
    auto frame = candidate.actions_.inject(tick, std::span{events}.first(count));
    if (frame) {
        candidate.mode_ = Mode::fixed;
        *this = std::move(candidate);
    }
    return frame;
}

Result<std::vector<ActionEvent>> ActionBindings::sample(const InputSnapshot& input) & {
    if (mode_ == Mode::fixed || actions_.names().empty())
        return rejected("Sampling requires a valid capture map");
    std::array<ActionEvent, maximum_action_events> events{};
    auto candidate = *this;
    const auto count = candidate.collect(input, events);
    const auto used = std::span{events}.first(count);
    std::vector<ActionEvent> result{used.begin(), used.end()};
    candidate.mode_ = Mode::capture;
    *this = std::move(candidate);
    return result;
}

} // namespace shark::client
