#include <catch2/catch_test_macros.hpp>

#include <QJsonDocument>
#include <QJsonObject>

#include "spot_json.hpp"

using namespace hl2::dxcluster;
using namespace hl2::gui;

TEST_CASE("SpotToJson encodes a known spot's fields, lat/lon resolved via LookupLatLon", "[gui]") {
    Spot spot;
    spot.dx = "G0ABC";
    spot.freqKhz = 14195.0;
    spot.band = "20M";
    spot.mode = "USB";

    QString json = SpotToJson(spot, "#22c55e");
    QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    REQUIRE(doc.isObject());
    QJsonObject obj = doc.object();

    REQUIRE(obj["dx"].toString().toStdString() == "G0ABC");
    REQUIRE(obj["freqKhz"].toDouble() == 14195.0);
    REQUIRE(obj["band"].toString().toStdString() == "20M");
    REQUIRE(obj["mode"].toString().toStdString() == "USB");
    REQUIRE(obj["color"].toString().toStdString() == "#22c55e");
    // "G0ABC" resolves to (54, -2) - the exact same known value
    // tests/logbook/dxcc_lookup_tests.cpp already asserts for LookupLatLon.
    REQUIRE(obj["lat"].toDouble() == 54.0);
    REQUIRE(obj["lon"].toDouble() == -2.0);
}

TEST_CASE("SpotToJson encodes null lat/lon for an unresolvable callsign", "[gui]") {
    Spot spot;
    spot.dx = "0000000";
    spot.freqKhz = 27555.0;
    spot.band = "11M";
    spot.mode = "AM";

    QString json = SpotToJson(spot, "#c026d3");
    QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
    REQUIRE(doc.isObject());
    QJsonObject obj = doc.object();

    REQUIRE(obj["dx"].toString().toStdString() == "0000000");
    REQUIRE(obj["lat"].isNull());
    REQUIRE(obj["lon"].isNull());
}
