#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include "../../app/hl2_gui/propagation_feed.hpp"
#include <QTimeZone>

using namespace hl2::gui;

namespace {

// The shape of the real feed (entries abridged): the station is a nested object, coordinates are text, longitudes run 0..360, and
// stale or empty entries are mixed in.
const char* kFeed = R"JSON([
 {"mufd": 28.827, "fof2": 8.6, "time": "2026-03-19T22:10:05",
  "station": {"code": "AU930", "longitude": "262.3", "name": "Austin, TX, USA", "latitude": "30.4", "id": 1}},
 {"mufd": 24.913, "fof2": 8.1, "time": "2026-09-26T08:35:01",
  "station": {"code": "EA036", "longitude": "353.3", "name": "El Arenosillo, Spain", "latitude": "37.1", "id": 2}},
 {"mufd": 31.5, "fof2": null, "time": "2026-09-26T08:20:00",
  "station": {"code": "JR055", "longitude": "139.5", "name": "Tokyo, Japan", "latitude": "35.7", "id": 3}},
 {"mufd": null, "fof2": 5.0, "time": "2026-09-26T08:30:00",
  "station": {"code": "NOMUF", "longitude": "10.0", "name": "No MUF", "latitude": "50.0", "id": 4}},
 {"mufd": 20.0, "fof2": 6.0, "time": "2026-09-26T08:30:00",
  "station": {"code": "NOPOS", "longitude": "abc", "name": "Bad position", "latitude": "50.0", "id": 5}},
 {"mufd": 20.0, "fof2": 6.0, "time": "2026-09-26T08:30:00",
  "station": {"code": "BADLAT", "longitude": "10.0", "name": "Impossible latitude", "latitude": "95.0", "id": 6}},
 {"mufd": 18.0, "fof2": 5.0, "time": "2026-09-26T04:00:00",
  "station": {"code": "OLD", "longitude": "5.0", "name": "Four and a half hours old", "latitude": "45.0", "id": 7}}
])JSON";

QDateTime Now() { return QDateTime(QDate(2026, 9, 26), QTime(8, 42, 0), QTimeZone::UTC); }

} // namespace

TEST_CASE("ParsePropagationJson reads the nested station form and normalises longitudes", "[propagation]") {
    const auto stations = ParsePropagationJson(QByteArray(kFeed), Now(), 360);
    // Austin (March) is stale, NOMUF/NOPOS/BADLAT are unusable; EA036, JR055 and the 4.5-hour-old station remain within 6 hours.
    REQUIRE(stations.size() == 3);
    REQUIRE(stations[0].code == "EA036");
    REQUIRE(stations[0].name == "El Arenosillo, Spain");
    REQUIRE(std::abs(stations[0].lat - 37.1) < 1e-9);
    REQUIRE(std::abs(stations[0].lon - (353.3 - 360.0)) < 1e-9);   // 353.3 east is 6.7 west
    REQUIRE(std::abs(stations[0].mufd - 24.913) < 1e-9);
    REQUIRE(stations[0].hasFof2);
    REQUIRE(stations[1].code == "JR055");
    REQUIRE(std::abs(stations[1].lon - 139.5) < 1e-9);
    REQUIRE_FALSE(stations[1].hasFof2);                            // fof2 was null
}

TEST_CASE("ParsePropagationJson honours the age limit", "[propagation]") {
    REQUIRE(ParsePropagationJson(QByteArray(kFeed), Now(), 60).size() == 2);      // the 4.5 hour old one drops out
    REQUIRE(ParsePropagationJson(QByteArray(kFeed), Now(), 400000).size() == 4);  // and with no real limit Austin (March) returns
}

TEST_CASE("ParsePropagationJson copes with odd input", "[propagation]") {
    REQUIRE(ParsePropagationJson(QByteArray(), Now()).isEmpty());
    REQUIRE(ParsePropagationJson(QByteArray("not json"), Now()).isEmpty());
    REQUIRE(ParsePropagationJson(QByteArray("{}"), Now()).isEmpty());
    REQUIRE(ParsePropagationJson(QByteArray("[1, 2, \"x\"]"), Now()).isEmpty());
    // The flat form (lat/lon numbers) is accepted too, and an object wrapping a "stations" list.
    const auto flat = ParsePropagationJson(QByteArray(R"([{"mufd": 22.0, "time": "2026-09-26T08:00:00", "code": "X1", "lat": 10.5, "lon": -20.25}])"), Now());
    REQUIRE(flat.size() == 1);
    REQUIRE(flat[0].lon == -20.25);
    const auto wrapped = ParsePropagationJson(QByteArray(R"({"stations": [{"mufd": 22.0, "time": "2026-09-26T08:00:00", "lat": 1.0, "lon": 2.0}]})"), Now());
    REQUIRE(wrapped.size() == 1);
}

TEST_CASE("PropagationToScript builds the call the map page expects", "[propagation]") {
    const auto stations = ParsePropagationJson(QByteArray(kFeed), Now(), 360);
    const QString script = PropagationToScript(stations, 1780000000000LL);
    REQUIRE(script.startsWith("renderPropMap({"));
    REQUIRE(script.endsWith("})"));
    REQUIRE(script.contains("\"code\":\"EA036\""));
    REQUIRE(script.contains("\"lon\":-6.7"));
    REQUIRE(script.contains("\"fetchedAt\":1780000000000"));
    REQUIRE(PropagationToScript({}, 0).contains("\"stations\":[]"));
}
