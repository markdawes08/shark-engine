#pragma once

#include "shark/error.hpp"

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace shark {

inline constexpr std::size_t maximum_input_actions = 64;
inline constexpr std::size_t maximum_action_name_bytes = 64;
inline constexpr std::size_t maximum_action_events = 4 * maximum_input_actions;

// Shared starter catalog for offline play. A host may supply its own catalog.
inline constexpr std::array<std::string_view, 8> default_play_actions{
    "move.forward", "move.backward", "move.left", "move.right",
    "jump",         "interact",      "primary",   "restart"};

// hold synchronizes a level without inventing a press, e.g. after a paused interval.
enum class ActionEdge { press, release, repeat, hold };

// Names are borrowed only for the call. Retain a frame for recording.
struct ActionEvent {
    std::string_view name;
    ActionEdge edge;
};

struct ActionState {
    bool held{};
    bool pressed{};
    bool released{};
    bool repeated{};
    bool operator==(const ActionState&) const = default;
};

// Owned, immutable observation of one fixed tick. The catalog is shared by
// value owners and sorted by name, independent of mapping declaration order.
class ActionFrame final {
  public:
    [[nodiscard]] std::uint64_t tick() const noexcept {
        return tick_;
    }
    [[nodiscard]] std::span<const std::string> names() const& noexcept;
    std::span<const std::string> names() const&& = delete;
    [[nodiscard]] std::optional<ActionState> find(std::string_view name) const noexcept;

  private:
    friend class InputActions;
    using Catalog = std::shared_ptr<const std::vector<std::string>>;
    using Held = std::bitset<maximum_input_actions>;
    ActionFrame(Catalog names, std::uint64_t tick, Held prior) noexcept;
    Catalog names_;
    std::uint64_t tick_;
    Held prior_;
    std::array<ActionState, maximum_input_actions> states_{};
};

// A serialized, local input stream. The caller supplies the tick from its
// existing scheduler. There is no device, clock or network authority here.
class InputActions final {
  public:
    [[nodiscard]] static Result<InputActions> create(std::span<const std::string_view> names,
                                                     std::uint64_t first_tick = 0);

    [[nodiscard]] std::span<const std::string> names() const& noexcept;
    std::span<const std::string> names() const&& = delete;
    [[nodiscard]] std::uint64_t next_tick() const noexcept {
        return next_tick_;
    }
    [[nodiscard]] std::optional<bool> held(std::string_view name) const noexcept;

    // Fold successive captures into the next fixed tick without advancing it.
    // Cancellation discards pending changes and releases committed holds once.
    [[nodiscard]] Result<void> stage(std::span<const ActionEvent> events);
    void cancel_pending() noexcept;

    // Only a complete, ordered batch advances the stream. Empty ticks retain
    // held levels alone. Replay consumes an existing frame at the same boundary.
    [[nodiscard]] Result<ActionFrame> inject(std::uint64_t tick,
                                             std::span<const ActionEvent> events = {});
    [[nodiscard]] Result<void> replay(const ActionFrame& frame);

  private:
    InputActions(ActionFrame::Catalog names, std::uint64_t first_tick) noexcept;
    [[nodiscard]] Result<void> check_tick(std::uint64_t tick) const;
    [[nodiscard]] Result<ActionFrame> prepare(std::span<const ActionEvent> events) const;
    void commit(const ActionFrame& frame) noexcept;
    ActionFrame::Catalog names_;
    std::uint64_t next_tick_;
    ActionFrame::Held held_{};
    std::optional<ActionFrame> pending_;
};

} // namespace shark
