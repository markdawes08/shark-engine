#include <shark/input_actions.hpp>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

namespace {
using namespace shark;
using namespace std::string_view_literals;

template <typename T> T take(Result<T> result) {
    REQUIRE(result);
    return std::move(result).value();
}

TEST_CASE("Action catalogs own bounded, distinct names and recordings outlive the stream",
          "[input-actions]") {
    CHECK_FALSE(InputActions::create({}));
    CHECK_FALSE(InputActions::create(std::array{"run"sv, "jump"sv, "run"sv}));
    for (const auto name : {""sv, "bad name"sv, "run\0fast"sv})
        CHECK_FALSE(InputActions::create(std::array{name}));
    const std::string too_long(maximum_action_name_bytes + 1, 'z');
    CHECK_FALSE(InputActions::create(std::array<std::string_view, 1>{too_long}));

    const auto frame = [] {
        std::array<std::string, maximum_input_actions + 1> storage;
        std::array<std::string_view, maximum_input_actions + 1> names;
        for (std::size_t i = 0; i < storage.size(); ++i) {
            storage[i] = "ability.slot-" + std::to_string(i);
            names[i] = storage[i];
        }
        CHECK_FALSE(InputActions::create(names));
        storage[0].assign(maximum_action_name_bytes, 'z');
        names[0] = storage[0];
        auto input = take(InputActions::create(std::span{names}.first(maximum_input_actions)));
        storage[0].front() = 'x';
        REQUIRE(input.names().back().front() == 'z');
        return take(
            input.inject(0, std::array{ActionEvent{input.names().back(), ActionEdge::press}}));
    }();
    CHECK(frame.names().size() == maximum_input_actions);
    CHECK(frame.find(std::string(maximum_action_name_bytes, 'z')) == ActionState{true, true});
    CHECK(frame.find("ability.slot-1") == ActionState{});
    CHECK_FALSE(frame.find("Ability.slot-1"));
}

TEST_CASE("Ordered action edges coalesce once and replay against the original starting levels",
          "[input-actions]") {
    constexpr std::array names{"move_up"sv, "jump"sv};
    auto input = take(InputActions::create(names, 5));
    const auto first = take(input.inject(5, std::array{ActionEvent{"jump", ActionEdge::press},
                                                       ActionEvent{"jump", ActionEdge::repeat},
                                                       ActionEvent{"jump", ActionEdge::release},
                                                       ActionEvent{"move_up", ActionEdge::hold}}));
    CHECK(first.tick() == 5);
    CHECK(first.find("jump") == ActionState{false, true, true, true});
    CHECK(first.find("move_up") == ActionState{true});
    const auto second = take(input.inject(6, std::array{ActionEvent{"move_up", ActionEdge::press},
                                                        ActionEvent{"move_up", ActionEdge::release},
                                                        ActionEvent{"move_up", ActionEdge::press},
                                                        ActionEvent{"jump", ActionEdge::release}}));
    CHECK(second.find("move_up") == ActionState{true, true, true});
    CHECK(second.find("jump") == ActionState{});

    auto replay = take(InputActions::create(std::array{"jump"sv, "move_up"sv}, 5));
    CHECK_FALSE(replay.replay(second));
    REQUIRE(replay.replay(first));
    CHECK_FALSE(replay.replay(first));
    REQUIRE(replay.replay(second));
    const auto next = take(replay.inject(7));
    CHECK(next.find("move_up") == ActionState{true});
    CHECK(next.find("jump") == ActionState{});

    auto other = take(InputActions::create(std::array{"jump"sv, "move_down"sv}, 5));
    CHECK_FALSE(other.replay(first));
    CHECK(other.next_tick() == 5);
    auto neutral = take(InputActions::create(names, 6));
    CHECK_FALSE(neutral.replay(second));
    CHECK(neutral.next_tick() == 6);
    CHECK(neutral.held("move_up") == false);
}

TEST_CASE("Capture staging preserves pending taps and cancellation only releases committed holds",
          "[input-actions]") {
    constexpr std::array names{"jump"sv, "use"sv};
    auto stream = take(InputActions::create(names));
    const auto first = take(stream.inject(0, std::array{ActionEvent{"use", ActionEdge::press}}));
    auto recorder = stream;
    const auto empty = take(recorder.inject(1));
    REQUIRE(stream.stage(std::array{ActionEvent{"jump", ActionEdge::press}}));
    CHECK(stream.next_tick() == 1);
    CHECK(stream.held("jump") == false);
    CHECK_FALSE(stream.replay(empty));
    CHECK_FALSE(stream.stage(std::array{ActionEvent{"jump", ActionEdge::release},
                                        ActionEvent{"jump", ActionEdge::repeat}}));
    REQUIRE(stream.stage(std::array{ActionEvent{"jump", ActionEdge::release}}));
    const auto tap = take(stream.inject(1));
    CHECK(tap.find("jump") == ActionState{false, true, true});
    CHECK(tap.find("use") == ActionState{true});

    REQUIRE(stream.stage(std::array{ActionEvent{"jump", ActionEdge::press},
                                    ActionEvent{"use", ActionEdge::repeat}}));
    stream.cancel_pending();
    stream.cancel_pending();
    const auto neutral = take(stream.inject(2));
    CHECK(neutral.find("use") == ActionState{false, false, true});
    CHECK(neutral.find("jump") == ActionState{});
    auto replay = take(InputActions::create(names));
    REQUIRE(replay.replay(first));
    REQUIRE(replay.replay(tap));
    REQUIRE(replay.replay(neutral));
    CHECK(take(replay.inject(3)).find("use") == ActionState{});
}

TEST_CASE("Invalid input batches leave the entire tick available for correction",
          "[input-actions]") {
    constexpr std::array names{"run"sv};
    constexpr auto end = std::numeric_limits<std::uint64_t>::max();
    CHECK_FALSE(InputActions::create(names, end));
    auto input = take(InputActions::create(names, end - 1));
    CHECK_FALSE(input.inject(end - 2));
    for (const auto invalid : {ActionEvent{"unknown", ActionEdge::press},
                               ActionEvent{"run", static_cast<ActionEdge>(99)}}) {
        CHECK_FALSE(
            input.inject(end - 1, std::array{ActionEvent{"run", ActionEdge::press}, invalid}));
        CHECK(input.held("run") == false);
    }
    CHECK_FALSE(input.inject(end - 1, std::array{ActionEvent{"run", ActionEdge::repeat}}));
    std::array<ActionEvent, maximum_action_events + 1> events;
    events.fill({"run", ActionEdge::press});
    CHECK_FALSE(input.inject(end - 1, events));
    const auto final = take(input.inject(end - 1, std::span{events}.first(maximum_action_events)));
    CHECK(final.find("run") == ActionState{true, true});
    CHECK_FALSE(input.inject(end));
    CHECK(input.next_tick() == end);
}
} // namespace
