#include <catch2/catch_test_macros.hpp>

#include "solar_weather_parse.hpp"

using namespace hl2::gui;

TEST_CASE("ParseLatestKIndexKp reads Kp and a_running from the last (most recent) array element", "[gui]") {
    QByteArray json = R"([
        {"time_tag":"2026-09-25T21:00:00","Kp":2.0,"a_running":7,"station_count":8},
        {"time_tag":"2026-09-26T00:00:00","Kp":3.33,"a_running":18,"station_count":8}
    ])";
    std::optional<int> a;
    auto kp = ParseLatestKIndexKp(json, &a);
    REQUIRE(kp.has_value());
    REQUIRE(*kp == 3.33);
    REQUIRE(a.has_value());
    REQUIRE(*a == 18);
}

TEST_CASE("ParseLatestKIndexKp works without an outA pointer", "[gui]") {
    QByteArray json = R"([{"time_tag":"2026-09-26T00:00:00","Kp":3.33,"a_running":18}])";
    auto kp = ParseLatestKIndexKp(json);
    REQUIRE(kp.has_value());
    REQUIRE(*kp == 3.33);
}

TEST_CASE("ParseLatestKIndexKp returns nullopt for invalid JSON, non-arrays, or missing Kp", "[gui]") {
    REQUIRE_FALSE(ParseLatestKIndexKp("not json at all").has_value());
    REQUIRE_FALSE(ParseLatestKIndexKp(R"({"Kp": 3.33})").has_value()); // object, not array
    REQUIRE_FALSE(ParseLatestKIndexKp("[]").has_value()); // empty array
    REQUIRE_FALSE(ParseLatestKIndexKp(R"([{"time_tag":"2026-09-26T00:00:00"}])").has_value()); // missing Kp
}

TEST_CASE("ParseLatestSfiFlux reads flux from the first (most recent) array element", "[gui]") {
    QByteArray json = R"([
        {"time_tag":"2026-10-02T22:00:00","frequency":2800,"flux":92.0},
        {"time_tag":"2026-10-02T18:00:00","frequency":2800,"flux":90.5}
    ])";
    auto flux = ParseLatestSfiFlux(json);
    REQUIRE(flux.has_value());
    REQUIRE(*flux == 92.0);
}

TEST_CASE("ParseLatestSfiFlux returns nullopt for invalid JSON, non-arrays, or missing flux", "[gui]") {
    REQUIRE_FALSE(ParseLatestSfiFlux("not json at all").has_value());
    REQUIRE_FALSE(ParseLatestSfiFlux(R"({"flux": 92.0})").has_value()); // object, not array
    REQUIRE_FALSE(ParseLatestSfiFlux("[]").has_value()); // empty array
    REQUIRE_FALSE(ParseLatestSfiFlux(R"([{"time_tag":"2026-10-02T22:00:00"}])").has_value()); // missing flux
}
