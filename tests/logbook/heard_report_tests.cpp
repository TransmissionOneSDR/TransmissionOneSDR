#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "hl2/beacon/ncdxf.hpp"
#include "hl2/logbook/heard_report.hpp"

using namespace hl2::logbook;
using Catch::Approx;

TEST_CASE("Heard: PSK Reporter XML is parsed, incomplete elements skipped, entities decoded", "[heard]") {
    const std::string xml =
        "<?xml version=\"1.0\"?><receptionReports currentSeconds=\"1700000500\">"
        "<receptionReport receiverCallsign=\"DL1ABC\" receiverLocator=\"JO62\" senderCallsign=\"G0XYZ\" senderLocator=\"IO91\" "
        "frequency=\"14074800\" flowStartSeconds=\"1700000000\" mode=\"FT8\" isSender=\"1\" sNR=\"-12\" />"
        "<receptionReport receiverCallsign=\"K1&amp;Q\" frequency=\"7040000\" flowStartSeconds=\"1700000100\" mode=\"WSPR\" />"
        "<receptionReport receiverLocator=\"FN31\" frequency=\"7040000\" />"
        "<receptionReport receiverCallsign=\"NOFREQ\" />"
        "</receptionReports>";
    const auto reports = ParsePskReporterReports(xml);
    REQUIRE(reports.size() == 2);
    CHECK(reports[0].receiverCall == "DL1ABC");
    CHECK(reports[0].receiverLocator == "JO62");
    CHECK(reports[0].frequencyHz == Approx(14'074'800.0));
    CHECK(reports[0].mode == "FT8");
    REQUIRE(reports[0].snrDb.has_value());
    CHECK(*reports[0].snrDb == -12);
    CHECK(reports[0].timeUnix == 1700000000);
    CHECK(reports[1].receiverCall == "K1&Q");
    CHECK_FALSE(reports[1].snrDb.has_value());
    CHECK(ParsePskReporterReports("").empty());
    CHECK(ParsePskReporterReports("<receptionReports></receptionReports>").empty());
}

TEST_CASE("Heard: Maidenhead centres and band names", "[heard]") {
    const auto ny = MaidenheadCentre("FN30as");
    REQUIRE(ny.has_value());
    CHECK(ny->first == Approx(40.7708).margin(0.01));
    CHECK(ny->second == Approx(-73.9583).margin(0.01));
    const auto four = MaidenheadCentre("jo62");
    REQUIRE(four.has_value());
    CHECK(four->first == Approx(52.5).margin(0.001));
    CHECK(four->second == Approx(13.0).margin(0.001));
    CHECK_FALSE(MaidenheadCentre("ZZ99").has_value());
    CHECK_FALSE(MaidenheadCentre("FN3").has_value());
    CHECK_FALSE(MaidenheadCentre("FN30zz").has_value());

    CHECK(HeardBandName(14'074'800.0) == "20m");
    CHECK(HeardBandName(7'040'000.0) == "40m");
    CHECK(HeardBandName(50'313'000.0) == "6m");
    CHECK(HeardBandName(11'000'000.0).empty());
}

TEST_CASE("Beacons: schedule matches the published NCDXF table", "[beacon]") {
    using namespace hl2::beacon;
    // 00:00 slot 0: 14.100 4U1UN, 18.110 YV5B, 21.150 OA4B, 24.930 LU4AA, 28.200 CS3B
    const char* slot0[] = {"4U1UN", "YV5B", "OA4B", "LU4AA", "CS3B"};
    const char* slot1[] = {"VE8AT", "4U1UN", "YV5B", "OA4B", "LU4AA"};
    const char* slot2[] = {"W6WX", "VE8AT", "4U1UN", "YV5B", "OA4B"};
    for (int f = 0; f < 5; ++f) {
        CHECK(kBeacons[static_cast<size_t>(BeaconOnAir(f, 0))].call == slot0[f]);
        CHECK(kBeacons[static_cast<size_t>(BeaconOnAir(f, 1))].call == slot1[f]);
        CHECK(kBeacons[static_cast<size_t>(BeaconOnAir(f, 2))].call == slot2[f]);
    }
    // inverse
    for (int b = 0; b < 18; ++b) {
        for (int f = 0; f < 5; ++f) CHECK(BeaconOnAir(f, SlotOfBeacon(b, f)) == b);
    }
    // slots follow UTC time: 3-minute cycle starting on minutes divisible by 3
    CHECK(SlotAt(0.0) == 0);
    CHECK(SlotAt(9.9) == 0);
    CHECK(SlotAt(10.0) == 1);
    CHECK(SlotAt(179.9) == 17);
    CHECK(SlotAt(180.0) == 0);
    CHECK(SlotAt(1700000000.0) == static_cast<int>(std::fmod(1700000000.0, 180.0) / 10.0));
    CHECK(SecondsIntoSlot(23.5) == Approx(3.5));
    CHECK(SlotAt(-1.0) == 17);   // negative times wrap rather than index out of range
}

#include "hl2/beacon/beacon_listener.hpp"

TEST_CASE("Beacon listener: steps frequencies one slot at a time and reports heard / not heard", "[beacon]") {
    using namespace hl2::beacon;
    BeaconListener listener;
    listener.SetEnabledFrequencies({true, false, true, false, false});   // 14.100 and 21.150 only
    listener.Start();

    // slot 0 at t = 1800 (a cycle start): flat noise around -110 dBm on the first frequency
    std::vector<int> tunes;
    std::vector<BeaconResult> results;
    auto feedSlot = [&](double slotStart, auto level) {
        for (int i = 0; i < 100; ++i) {
            const double dt = i * 0.1;
            const auto u = listener.Feed(slotStart + dt, level(dt));
            if (u.tuneToFrequencyIndex) tunes.push_back(*u.tuneToFrequencyIndex);
            if (u.result) results.push_back(*u.result);
        }
    };
    feedSlot(1800.0, [](double) { return -110.0; });                                   // 14.100: nothing
    feedSlot(1810.0, [](double dt) { return std::fmod(dt, 1.0) < 0.5 ? -70.0 : -105.0; });   // 21.150: keyed signal
    feedSlot(1820.0, [](double) { return -110.0; });                                   // back to 14.100; this feed also closes the 21.150 slot
    REQUIRE(tunes.size() == 3);
    CHECK(tunes[0] == 0);
    CHECK(tunes[1] == 2);
    CHECK(tunes[2] == 0);
    REQUIRE(results.size() == 2);
    CHECK(results[0].frequencyIndex == 0);
    CHECK_FALSE(results[0].heard);
    CHECK(results[0].beaconIndex == BeaconOnAir(0, SlotAt(1800.0)));
    CHECK(results[1].frequencyIndex == 2);
    CHECK(results[1].heard);
    CHECK(results[1].riseDb > 20.0);
    CHECK(results[1].beaconIndex == BeaconOnAir(2, SlotAt(1810.0)));

    listener.Stop();
    CHECK(listener.CurrentFrequencyIndex() == -1);
    CHECK_FALSE(listener.Feed(2000.0, -100.0).tuneToFrequencyIndex.has_value());
}

TEST_CASE("Beacon listener: a slot with too few readings is never reported as heard", "[beacon]") {
    using namespace hl2::beacon;
    BeaconListener listener;
    listener.Start();
    listener.Feed(1800.0, -100.0);
    listener.Feed(1805.0, -60.0);   // two readings only
    const auto u = listener.Feed(1810.0, -100.0);
    REQUIRE(u.result.has_value());
    CHECK_FALSE(u.result->heard);
}
