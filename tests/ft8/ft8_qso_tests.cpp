#include <catch2/catch_test_macros.hpp>

#include "hl2/ft8/ft8_qso.hpp"
#include "hl2/ft8/ft8_rx.hpp"

using namespace hl2::ft8;

// Fields below mirror the QEX paper's own worked QSO example in Section 7
// (Tx1-Tx6: "CQ K1JT FN20" / "K1JT K9AN EN50" / "K9AN K1JT -10" /
// "K1JT K9AN R-12" / "K9AN K1JT RRR" / "K1JT K9AN 73") with the roles
// swapped to "me" = K1JT (the caller) throughout, per the paper's own
// "all messages bear the transmitting station's call sign" rule this
// module's header documents.
TEST_CASE("The six QSO message builders match the paper's own Tx1-Tx6 wording", "[ft8]") {
    CHECK(FormatFt8Message(BuildCqMessage("K1JT", "FN20")) == "CQ K1JT FN20");
    CHECK(FormatFt8Message(BuildReplyMessage("K9AN", "K1JT", "FN20")) == "K9AN K1JT FN20");
    CHECK(FormatFt8Message(BuildReportMessage("K9AN", "K1JT", "-12")) == "K9AN K1JT -12");
    CHECK(FormatFt8Message(BuildRogerReportMessage("K9AN", "K1JT", "-12")) == "K9AN K1JT R-12");
    CHECK(FormatFt8Message(BuildRrrMessage("K9AN", "K1JT")) == "K9AN K1JT RRR");
    CHECK(FormatFt8Message(BuildRrrMessage("K9AN", "K1JT")) != "K9AN K1JT RRR "); // no trailing space
    CHECK(FormatFt8Message(Build73Message("K9AN", "K1JT")) == "K9AN K1JT 73");
}

TEST_CASE("SynthesizeMessageAudio produces audio that DecodeFt8Audio recovers back to the same message", "[ft8]") {
    // The real end-to-end proof that the composer's output is usable, not
    // just that PackStandardMessage accepts it: synthesize each of the
    // six macro messages and decode the resulting audio back.
    struct Case { StandardMessageFields fields; };
    const Case cases[] = {
        {BuildCqMessage("K1JT", "FN20")},
        {BuildReplyMessage("K9AN", "K1JT", "FN20")},
        {BuildReportMessage("K9AN", "K1JT", "-12")},
        {BuildRogerReportMessage("K9AN", "K1JT", "-12")},
        {BuildRrrMessage("K9AN", "K1JT")},
        {Build73Message("K9AN", "K1JT")},
    };
    for (const auto& c : cases) {
        INFO("message " << FormatFt8Message(c.fields));
        const auto audio = SynthesizeMessageAudio(c.fields, 1000.0f, 12000.0f);
        REQUIRE(audio.has_value());
        const auto decoded = DecodeFt8Audio(*audio, 12000.0f, 997.0, 1003.0, 3.125, 0.05, 0.01);
        REQUIRE(decoded.has_value());
        CHECK(decoded->call1 == c.fields.call1);
        CHECK(decoded->call2 == c.fields.call2);
        CHECK(decoded->ackR == c.fields.ackR);
        CHECK(decoded->gridOrReport == c.fields.gridOrReport);
    }
}

TEST_CASE("SynthesizeMessageAudio returns nullopt for a message PackStandardMessage would reject", "[ft8]") {
    StandardMessageFields bad;
    bad.call1 = "K9AN";
    bad.call2 = "K1JT";
    bad.gridOrReport = "NOTVALID";
    CHECK(!SynthesizeMessageAudio(bad, 1000.0f, 12000.0f).has_value());
}
