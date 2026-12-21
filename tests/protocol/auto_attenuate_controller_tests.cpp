#include <catch2/catch_test_macros.hpp>

#include "hl2/protocol/auto_attenuate_controller.hpp"

using namespace hl2::protocol;
using Clock = std::chrono::steady_clock;

// These tests are the specification of the controller's behaviour (see auto_attenuate_controller.hpp): a leaky
// overload counter that must exceed 3, a 3 dB step up capped so auto-attenuation tops out at 30, an optional 1 dB
// recovery after a quiet hold period, floored at -28, and a hold timer that overload keeps restarting.

TEST_CASE("AutoAttenuateController requires 4 consecutive overloaded ticks before stepping", "[protocol]") {
    AutoAttenuateController controller;
    Clock::time_point t = Clock::now();

    // The counter rises by 1 per overloaded tick and must exceed 3, so the 4th consecutive tick is the first to act.
    REQUIRE_FALSE(controller.Tick(true, 0, t).has_value());
    REQUIRE_FALSE(controller.Tick(true, 0, t).has_value());
    REQUIRE_FALSE(controller.Tick(true, 0, t).has_value());
    auto step = controller.Tick(true, 0, t);
    REQUIRE(step.has_value());
    REQUIRE(*step == 3);
}

TEST_CASE("AutoAttenuateController steps up by 3dB while sustained-overloaded", "[protocol]") {
    AutoAttenuateController controller;
    Clock::time_point t = Clock::now();
    for (int i = 0; i < 4; i++) (void)controller.Tick(true, 0, t);

    auto step = controller.Tick(true, 3, t);
    REQUIRE(step.has_value());
    REQUIRE(*step == 6);
}

TEST_CASE("AutoAttenuateController's automatic ceiling is 30 - it never steps to 31", "[protocol]") {
    AutoAttenuateController controller;
    Clock::time_point t = Clock::now();
    for (int i = 0; i < 4; i++) (void)controller.Tick(true, 0, t);

    // A step is only taken when a whole 3 dB still fits under 30: from 27 it goes to 30, from 28 or 30 it is
    // refused, so the last dB up to 31 is left to the operator.
    auto stepAt27 = controller.Tick(true, 27, t);
    REQUIRE(stepAt27.has_value());
    REQUIRE(*stepAt27 == 30);
    REQUIRE(*stepAt27 == AutoAttenuateController::MaxAutoAttenuationDb);

    REQUIRE_FALSE(controller.Tick(true, 28, t).has_value());
    REQUIRE_FALSE(controller.Tick(true, 30, t).has_value());
}

TEST_CASE("AutoAttenuateController does not recover without UndoEnabled", "[protocol]") {
    AutoAttenuateController controller;
    controller.UndoEnabled = false;
    Clock::time_point t = Clock::now();
    (void)controller.Tick(true, 0, t); // establish the timing baseline, no overload sustained yet

    auto result = controller.Tick(false, 10, t + std::chrono::seconds(30));
    REQUIRE_FALSE(result.has_value());
}

TEST_CASE("AutoAttenuateController eases back by 1dB once the hold delay has elapsed", "[protocol]") {
    AutoAttenuateController controller;
    controller.UndoEnabled = true;
    controller.HoldDelaySeconds = 5.0;
    Clock::time_point t = Clock::now();
    (void)controller.Tick(false, 10, t); // establishes the hold timer's starting point

    REQUIRE_FALSE(controller.Tick(false, 10, t + std::chrono::seconds(3)).has_value());

    auto result = controller.Tick(false, 10, t + std::chrono::seconds(6));
    REQUIRE(result.has_value());
    REQUIRE(*result == 9);
}

TEST_CASE("AutoAttenuateController's recovery floor is -28, below the attenuator's zero point", "[protocol]") {
    AutoAttenuateController controller;
    controller.UndoEnabled = true;
    controller.HoldDelaySeconds = 0.0;
    Clock::time_point t = Clock::now();
    (void)controller.Tick(false, -28, t);

    // Already at the floor, so no further step down is ever offered. (Negative values mean MORE receiver gain than
    // the zero point - the HL2's gain register has that extra range.)
    auto result = controller.Tick(false, -28, t + std::chrono::seconds(1));
    REQUIRE_FALSE(result.has_value());
}

TEST_CASE("AutoAttenuateController can recover below 0 down toward -28", "[protocol]") {
    AutoAttenuateController controller;
    controller.UndoEnabled = true;
    controller.HoldDelaySeconds = 0.0;
    Clock::time_point t = Clock::now();
    (void)controller.Tick(false, 0, t);

    auto result = controller.Tick(false, 0, t + std::chrono::seconds(1));
    REQUIRE(result.has_value());
    REQUIRE(*result == -1);
}

TEST_CASE("AutoAttenuateController keeps restarting the hold timer while overloaded, even when the ceiling blocks the step", "[protocol]") {
    // A long overload that is already at the ceiling must keep pushing the recovery hold out, not let it expire
    // while the overload is still happening.
    AutoAttenuateController controller;
    controller.UndoEnabled = true;
    controller.HoldDelaySeconds = 5.0;
    Clock::time_point t = Clock::now();
    for (int i = 0; i < 4; i++) (void)controller.Tick(true, 28, t); // sustained overload at the ceiling - every step blocked

    // 10 s later, still overloaded: the overload branch wins and no recovery is offered.
    auto result = controller.Tick(true, 28, t + std::chrono::seconds(10));
    REQUIRE_FALSE(result.has_value());
}

TEST_CASE("AutoAttenuateController's overload counter leaks: clean ticks cancel earlier overloaded ones", "[protocol]") {
    AutoAttenuateController controller;
    Clock::time_point t = Clock::now();
    // Three overloaded then three clean ticks bring the counter back to 0, so it takes four more to act.
    for (int i = 0; i < 3; i++) (void)controller.Tick(true, 0, t);
    for (int i = 0; i < 3; i++) (void)controller.Tick(false, 0, t);
    for (int i = 0; i < 3; i++) REQUIRE_FALSE(controller.Tick(true, 0, t).has_value());
    REQUIRE(controller.Tick(true, 0, t).has_value());
}

TEST_CASE("AutoAttenuateController::Reset forgets accumulated overload", "[protocol]") {
    AutoAttenuateController controller;
    Clock::time_point t = Clock::now();
    for (int i = 0; i < 3; i++) (void)controller.Tick(true, 0, t);
    controller.Reset();
    // After a reset the count starts again, so the next overloaded tick is only the first of four.
    REQUIRE_FALSE(controller.Tick(true, 0, t).has_value());
}
