#include <catch2/catch_test_macros.hpp>

#include "tx_log.hpp"

using namespace hl2::gui;

TEST_CASE("TX log lines round-trip", "[gui]") {
    TxLogSample s{1'700'000'000'000, 14.2505, 87.456, 1.37};
    TxLogSample back;
    REQUIRE(ParseTxLogLine(FormatTxLogLine(s), back));
    CHECK(back.epochMs == s.epochMs);
    CHECK(back.mhz == 14.2505);
    CHECK(back.forwardWatts == 87.46);
    CHECK(back.swr == 1.37);
    CHECK_FALSE(ParseTxLogLine("", back));
    CHECK_FALSE(ParseTxLogLine("garbage", back));
}

TEST_CASE("SummariseTxLog groups by band and ignores unkeyed seconds", "[gui]") {
    std::vector<TxLogSample> samples = {
        {1000, 14.250, 100.0, 1.2}, {2000, 14.250, 90.0, 2.0}, {3000, 14.250, 0.1, 9.9},   // last one has no power
        {4000, 7.100, 50.0, 1.5},
    };
    const auto rows = SummariseTxLog(samples);
    REQUIRE(rows.size() == 2);
    CHECK(rows[0].band == "40M");   // ordered by frequency
    CHECK(rows[1].band == "20M");
    CHECK(rows[1].samples == 2);
    CHECK(rows[1].avgWatts == 95.0);
    CHECK(rows[1].maxWatts == 100.0);
    CHECK(rows[1].maxSwr == 2.0);
    CHECK(rows[1].lastEpochMs == 2000);
}

TEST_CASE("TrimTxLogSamples drops samples older than the keep window", "[gui]") {
    const int64_t day = 24LL * 3600 * 1000;
    const int64_t now = 200 * day;
    std::vector<TxLogSample> samples = {{now - 100 * day, 14.2, 50, 1.2}, {now - 89 * day, 14.2, 60, 1.3}, {now - 1 * day, 7.1, 70, 1.4}};
    const auto kept = TrimTxLogSamples(samples, now, 90);
    REQUIRE(kept.size() == 2);
    CHECK(kept[0].forwardWatts == 60);
    CHECK(kept[1].forwardWatts == 70);
    CHECK(TrimTxLogSamples({}, now, 90).empty());
}
