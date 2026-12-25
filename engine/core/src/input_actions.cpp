#include "shark/input_actions.hpp"

#include <algorithm>
#include <limits>
#include <utility>

namespace shark {
namespace {
Error invalid(ErrorCode code, const char* message) {
    return Error{code, message, {.operation = "input.actions"}};
}

bool valid_name(std::string_view name) noexcept {
    return !name.empty() && name.size() <= maximum_action_name_bytes &&
           std::all_of(name.begin(), name.end(), [](char c) {
               return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                      c == '.' || c == '_' || c == '-';
           });
}

std::optional<std::size_t> slot(std::span<const std::string> names,
                                std::string_view name) noexcept {
    if (name.size() > maximum_action_name_bytes)
        return {};
    auto found = std::lower_bound(names.begin(), names.end(), name);
    if (found == names.end() || *found != name)
        return {};
    return static_cast<std::size_t>(found - names.begin());
}
} // namespace

ActionFrame::ActionFrame(Catalog names, std::uint64_t tick, Held prior) noexcept
    : names_(std::move(names)), tick_(tick), prior_(prior) {
    for (std::size_t i = 0; i < names_->size(); ++i)
        states_[i].held = prior_[i];
}

std::span<const std::string> ActionFrame::names() const& noexcept {
    return names_ ? std::span<const std::string>{*names_} : std::span<const std::string>{};
}

std::optional<ActionState> ActionFrame::find(std::string_view name) const noexcept {
    const auto index = slot(names(), name);
    if (!index)
        return {};
    return states_[*index];
}

InputActions::InputActions(ActionFrame::Catalog names, std::uint64_t first_tick) noexcept
    : names_(std::move(names)), next_tick_(first_tick) {}

Result<InputActions> InputActions::create(std::span<const std::string_view> names,
                                          std::uint64_t first_tick) {
    if (names.empty() || names.size() > maximum_input_actions ||
        first_tick == std::numeric_limits<std::uint64_t>::max())
        return invalid(ErrorCode::invalid_configuration,
                       "Expected 1..64 actions and a usable first tick");
    std::vector<std::string> catalog;
    catalog.reserve(names.size());
    for (const auto name : names) {
        if (!valid_name(name))
            return invalid(
                ErrorCode::invalid_id,
                "Action names need 1..64 ASCII letters, digits, dots, underscores or hyphens");
        catalog.emplace_back(name);
    }
    std::sort(catalog.begin(), catalog.end());
    if (std::adjacent_find(catalog.begin(), catalog.end()) != catalog.end())
        return invalid(ErrorCode::invalid_configuration, "Duplicate action name");
    return InputActions{std::make_shared<const std::vector<std::string>>(std::move(catalog)),
                        first_tick};
}

std::span<const std::string> InputActions::names() const& noexcept {
    return names_ ? std::span<const std::string>{*names_} : std::span<const std::string>{};
}

std::optional<bool> InputActions::held(std::string_view name) const noexcept {
    const auto index = slot(names(), name);
    if (!index)
        return {};
    return held_[*index];
}

Result<void> InputActions::check_tick(std::uint64_t tick) const {
    if (!names_ || tick != next_tick_ || tick == std::numeric_limits<std::uint64_t>::max())
        return invalid(ErrorCode::conflict,
                       "Action stream needs its next tick and room to advance");
    return {};
}

void InputActions::commit(const ActionFrame& frame) noexcept {
    for (std::size_t i = 0; i < names_->size(); ++i)
        held_[i] = frame.states_[i].held;
    ++next_tick_;
}

Result<ActionFrame> InputActions::inject(std::uint64_t tick, std::span<const ActionEvent> events) {
    if (auto valid = check_tick(tick); !valid)
        return valid.error();
    if (events.size() > maximum_action_events)
        return invalid(ErrorCode::invalid_argument, "Too many action events on one tick");

    ActionFrame frame{names_, tick, held_};
    for (const auto& event : events) {
        const auto index = slot(names(), event.name);
        if (!index)
            return invalid(ErrorCode::invalid_id, "Unknown action name");
        auto& state = frame.states_[*index];
        switch (event.edge) {
        case ActionEdge::press:
            state.pressed |= !state.held;
            state.held = true;
            break;
        case ActionEdge::hold:
            state.held = true;
            break;
        case ActionEdge::release:
            state.released |= state.held;
            state.held = false;
            break;
        case ActionEdge::repeat:
            if (!state.held)
                return invalid(ErrorCode::invalid_argument, "Repeat needs a held action");
            state.repeated = true;
            break;
        default:
            return invalid(ErrorCode::invalid_argument, "Unknown action edge");
        }
    }
    commit(frame);
    return frame;
}

Result<void> InputActions::replay(const ActionFrame& frame) {
    if (auto valid = check_tick(frame.tick()); !valid)
        return valid.error();
    if (!frame.names_ || frame.prior_ != held_ ||
        (names_ != frame.names_ && *names_ != *frame.names_))
        return invalid(ErrorCode::conflict,
                       "Recorded actions require the same catalog and prior held levels");
    commit(frame);
    return {};
}

} // namespace shark
