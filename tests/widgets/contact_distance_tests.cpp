#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <QSettings>
#include <QTemporaryDir>

#include "contact_distance.hpp"

using namespace hl2::gui;
using Catch::Approx;

namespace {

// Settings of its own, in a temporary folder: never the program's.
struct OwnSettings {
    QTemporaryDir folder;
    QSettings::Format oldFormat = QSettings::defaultFormat();
    QString oldOrganisation = QCoreApplication::organizationName();
    OwnSettings() {
        QCoreApplication::setOrganizationName("hl2-contact-distance-test");
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder.path());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings().clear();
    }
    ~OwnSettings() {
        QSettings::setDefaultFormat(oldFormat);
        QCoreApplication::setOrganizationName(oldOrganisation);
    }
};

}  // namespace

TEST_CASE("No distance until the home location is set", "[distance]") {
    const OwnSettings own;
    CHECK_FALSE(ReadHomeLocation().has_value());
    CHECK_FALSE(FindContactDistance("DL1ABC", "20M", "JO62").has_value());
}

TEST_CASE("Distance and beam heading from home", "[distance]") {
    const OwnSettings own;
    QSettings settings;
    settings.setValue("stats/homeLat", 54.71);    // a home position in Northern Ireland
    settings.setValue("stats/homeLon", -6.21);

    SECTION("a grid square is used and is not called approximate") {
        const auto berlin = FindContactDistance("DL1ABC", "20M", "JO62QM");
        REQUIRE(berlin.has_value());
        CHECK_FALSE(berlin->approximate);
        CHECK(berlin->km == Approx(1285).margin(60));
        CHECK(berlin->bearingDeg == Approx(95).margin(8));
        CHECK(ShortDistance(*berlin).contains(" km / "));
        CHECK_FALSE(ShortDistance(*berlin).startsWith('~'));
    }
    SECTION("without one it is the country's centre, marked approximate") {
        const auto germany = FindContactDistance("DL1ABC", "20M", "");
        REQUIRE(germany.has_value());
        CHECK(germany->approximate);
        CHECK(ShortDistance(*germany).startsWith('~'));
        CHECK(DistanceLine(*germany).contains("approx."));
    }
    SECTION("a grid that does not parse falls back to the country") {
        const auto germany = FindContactDistance("DL1ABC", "20M", "zz");
        REQUIRE(germany.has_value());
        CHECK(germany->approximate);
    }
    SECTION("a grid alone is enough; nothing at all is not") {
        CHECK(FindContactDistance("", "", "JO62").has_value());
        CHECK_FALSE(FindContactDistance("", "", "").has_value());
    }
    SECTION("the text") {
        CHECK(ShortDistance({1609.344, 0.0, false}) == "1,609 km / 1,000 mi");
        CHECK(DistanceLine({1609.344, 359.7, false}) == QString("Distance: 1,609 km (1,000 mi), beam 0%1").arg(QChar(0x00B0)));
    }
}
