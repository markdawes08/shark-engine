#include "../games/wayfarer/client/src/connected_input.hpp"

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <string>

TEST_CASE("Connected input capture suppresses movement without changing input",
          "[wayfarer-hud-layout]") {
    using namespace shark::client;
    using shark::wayfarer::detail::MoveDirection;
    using shark::wayfarer::detail::movement_direction;
    InputSnapshot input;
    input.focused = true;
    input.keys[static_cast<std::size_t>(Key::w) - 1].held = true;
    CHECK(movement_direction(input, false) == MoveDirection{0, -1000});
    CHECK(movement_direction(input, true) == MoveDirection{0, 0});
    CHECK(input.key(Key::w).held);
    input.focused = false;
    CHECK(movement_direction(input, false) == MoveDirection{0, 0});
    input.focused = true;
    input.keys[static_cast<std::size_t>(Key::d) - 1].held = true;
    CHECK(movement_direction(input, false) == MoveDirection{707, -707});
    CHECK(movement_direction(input, true) == MoveDirection{0, 0});
}

TEST_CASE("Tab selects only current confirmed targets and respects UI capture",
          "[wayfarer-hud-layout]") {
    using namespace shark;
    using namespace shark::client;
    using namespace shark::net;
    using shark::wayfarer::detail::advance_target;
    using shark::wayfarer::detail::next_target;
    const auto id = [](char digit) {
        auto value = StableId::parse(std::string{"10203040-5060-4070-8080-00000000000"} + digit);
        REQUIRE(value);
        return CombatTargetId{value.value()};
    };
    const auto first = id('1'), second = id('2'), stale = id('3');
    const std::array targets{CombatTargetState{first, 80, 0}, CombatTargetState{second, 70, 0}};
    InputSnapshot input;
    input.focused = true;
    input.keys[static_cast<std::size_t>(Key::tab) - 1].pressed = true;
    CHECK(advance_target(input, false));
    CHECK_FALSE(advance_target(input, true));
    input.focused = false;
    CHECK_FALSE(advance_target(input, false));
    input.focused = true;
    input.keys[static_cast<std::size_t>(Key::tab) - 1].pressed = false;
    CHECK_FALSE(advance_target(input, false));
    CHECK(next_target(targets, {}) == first);
    CHECK(next_target(targets, first) == second);
    CHECK(next_target(targets, second) == first);
    CHECK(next_target(targets, stale) == first);
    CHECK_FALSE(next_target({}, first));
}
