#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>
#include <vector>

#include "freedv_sort.hpp"

using namespace hl2::gui;

namespace {
std::string Sorted(FreeDvSortOrder order, std::vector<FreeDvSortRow> rows) {
    std::stable_sort(rows.begin(), rows.end(), [order](const auto& a, const auto& b) { return FreeDvLess(order, a, b); });
    std::string out;
    for (const auto& r : rows) out += r.callsign + " ";
    return out;
}
FreeDvSortRow Row(const char* call, const char* mode, const char* place, double mhz, bool tx, std::int64_t joined, double km) {
    FreeDvSortRow r;
    r.callsign = call; r.mode = mode; r.location = place; r.mhz = mhz; r.transmitting = tx; r.joinedMs = joined; r.distanceKm = km;
    return r;
}
}  // namespace

TEST_CASE("FreeDV sort orders put the right station first", "[freedvsort]") {
    const std::vector<FreeDvSortRow> rows = {
        Row("VK3A", "RADE", "Melbourne", 14.236, false, 300, 16900),
        Row("g4b", "RADE", "~ Leeds", 7.177, true, 100, 300),
        Row("DL1C", "700D", "", 0.0, false, 200, -1),
    };
    CHECK(Sorted(FreeDvSortOrder::TransmittingFirst, rows) == "g4b DL1C VK3A ");
    CHECK(Sorted(FreeDvSortOrder::Callsign, rows) == "DL1C g4b VK3A ");           // ignoring case
    CHECK(Sorted(FreeDvSortOrder::Frequency, rows) == "g4b VK3A DL1C ");          // unknown last
    CHECK(Sorted(FreeDvSortOrder::Mode, rows) == "DL1C g4b VK3A ");               // 700D, then RADE by call sign
    CHECK(Sorted(FreeDvSortOrder::Location, rows) == "g4b VK3A DL1C ");           // "~ " ignored, unknown last
    CHECK(Sorted(FreeDvSortOrder::Distance, rows) == "g4b VK3A DL1C ");           // unknown last
    CHECK(Sorted(FreeDvSortOrder::NewestFirst, rows) == "VK3A DL1C g4b ");
    CHECK(Sorted(FreeDvSortOrder::OldestFirst, rows) == "g4b DL1C VK3A ");
}

TEST_CASE("FreeDV sort never leaves a tie to chance", "[freedvsort]") {
    const std::vector<FreeDvSortRow> rows = {Row("B", "RADE", "", 14.1, false, 5, 10), Row("A", "RADE", "", 14.1, false, 5, 10)};
    for (int i = 0; i < static_cast<int>(FreeDvSortOrder::Count); ++i)
        CHECK(Sorted(static_cast<FreeDvSortOrder>(i), rows) == "A B ");
}

TEST_CASE("FreeDV distance is the great-circle distance", "[freedvsort]") {
    CHECK(FreeDvDistanceKm(0, 0, 0, 0) == 0.0);
    CHECK(FreeDvDistanceKm(51.5, -0.12, 48.85, 2.35) > 330.0);   // London to Paris
    CHECK(FreeDvDistanceKm(51.5, -0.12, 48.85, 2.35) < 350.0);
}
