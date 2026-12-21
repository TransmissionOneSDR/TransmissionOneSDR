#include <catch2/catch_test_macros.hpp>

#include "weather_forecast.hpp"

using namespace hl2::gui;

TEST_CASE("WmoCodeToText maps known codes and falls back on unknown ones", "[gui]") {
    REQUIRE(WmoCodeToText(0) == "Clear");
    REQUIRE(WmoCodeToText(3) == "Overcast");
    REQUIRE(WmoCodeToText(61) == "Light rain");
    REQUIRE(WmoCodeToText(95) == "Thunderstorm");
    REQUIRE(WmoCodeToText(12345) == QString::fromUtf8("\xE2\x80\x94")); // "—"
}

TEST_CASE("BuildOpenMeteoUrl embeds latitude/longitude with 6 decimal places", "[gui]") {
    QString url = BuildOpenMeteoUrl(51.507351, -0.127758);
    REQUIRE(url.contains("latitude=51.507351"));
    REQUIRE(url.contains("longitude=-0.127758"));
    REQUIRE(url.startsWith("https://api.open-meteo.com/v1/forecast?"));
}

TEST_CASE("ParseOpenMeteoResponse parses a well-formed response into current + forecast days", "[gui]") {
    QByteArray json = R"({
        "current": {
            "temperature_2m": 14.3,
            "relative_humidity_2m": 82.0,
            "wind_speed_10m": 11.6,
            "weather_code": 3
        },
        "daily": {
            "time": ["2026-08-30", "2026-08-31", "2026-09-01", "2026-09-02"],
            "weather_code": [3, 61, 1, 0],
            "temperature_2m_max": [16.2, 14.8, 17.1, 18.9],
            "temperature_2m_min": [9.4, 8.1, 8.9, 10.2]
        }
    })";

    auto data = ParseOpenMeteoResponse(json);
    REQUIRE(data.has_value());
    REQUIRE(data->tempC == 14);
    REQUIRE(data->desc == "Overcast");
    REQUIRE(data->windKmh == 12);
    REQUIRE(data->humidity == 82);
    REQUIRE(data->days.size() == 4);
    REQUIRE(data->days[0].date == "2026-08-30");
    REQUIRE(data->days[0].hiC == 16);
    REQUIRE(data->days[0].loC == 9);
    REQUIRE(data->days[1].desc == "Light rain");
    REQUIRE(data->days[3].desc == "Clear");
}

TEST_CASE("ParseOpenMeteoResponse returns nullopt for missing current/daily blocks", "[gui]") {
    REQUIRE_FALSE(ParseOpenMeteoResponse(R"({"current": {"temperature_2m": 10}})").has_value());
    REQUIRE_FALSE(ParseOpenMeteoResponse(R"({"daily": {"time": ["2026-08-30"]}})").has_value());
}

TEST_CASE("ParseOpenMeteoResponse returns nullopt for invalid JSON", "[gui]") {
    REQUIRE_FALSE(ParseOpenMeteoResponse("not json at all").has_value());
    REQUIRE_FALSE(ParseOpenMeteoResponse("[]").has_value()); // valid JSON, but not an object
}
