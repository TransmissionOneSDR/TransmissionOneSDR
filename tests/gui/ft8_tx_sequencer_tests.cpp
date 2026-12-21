#include <catch2/catch_test_macros.hpp>

#include "ft8_tx_sequencer.hpp"

using namespace hl2::gui;
using hl2::ft8::StandardMessageFields;

TEST_CASE("Ft8TxSequencer runs a full QSO as the calling (CQ) station", "[gui]") {
    Ft8TxSequencer seq("K1ABC", "FN20");
    seq.Start(Ft8TxState::CallingCq, "", std::nullopt, /*slotParity=*/0);

    auto cq = seq.MessageForSlot(0);
    REQUIRE(cq.has_value());
    REQUIRE(cq->call1 == "CQ");
    REQUIRE(cq->call2 == "K1ABC");
    REQUIRE(cq->gridOrReport == "FN20");
    seq.NoteSent();

    // W9XYZ replies with their own grid - addressed to me, no R yet.
    StandardMessageFields reply;
    reply.call1 = "K1ABC";
    reply.call2 = "W9XYZ";
    reply.gridOrReport = "EN50";
    seq.OnDecode(reply, /*decodeSnrDb=*/-8.0);
    REQUIRE(seq.State() == Ft8TxState::SendingReport);
    REQUIRE(seq.TargetCall() == "W9XYZ");

    auto report = seq.MessageForSlot(0);
    REQUIRE(report.has_value());
    REQUIRE(report->call1 == "W9XYZ");
    REQUIRE(report->call2 == "K1ABC");
    REQUIRE(report->ackR == false);
    REQUIRE(report->gridOrReport == "-08"); // rounded from the decode's own SNR
    seq.NoteSent();

    // W9XYZ acknowledges with their own roger-report.
    StandardMessageFields rogerReport;
    rogerReport.call1 = "K1ABC";
    rogerReport.call2 = "W9XYZ";
    rogerReport.ackR = true;
    rogerReport.gridOrReport = "+03";
    seq.OnDecode(rogerReport, -1.0);
    REQUIRE(seq.State() == Ft8TxState::SendingRrr);

    auto rrr = seq.MessageForSlot(0);
    REQUIRE(rrr.has_value());
    REQUIRE(rrr->gridOrReport == "RRR");
    seq.NoteSent();

    // W9XYZ's final 73 completes the QSO from my side too.
    StandardMessageFields seventyThree;
    seventyThree.call1 = "K1ABC";
    seventyThree.call2 = "W9XYZ";
    seventyThree.gridOrReport = "73";
    seq.OnDecode(seventyThree, 2.0);
    REQUIRE(seq.State() == Ft8TxState::Idle);
    REQUIRE_FALSE(seq.MessageForSlot(0).has_value());
}

TEST_CASE("Ft8TxSequencer runs a full QSO as the replying station", "[gui]") {
    Ft8TxSequencer seq("W9XYZ", "EN50");
    seq.Start(Ft8TxState::SendingReply, "K1ABC", std::nullopt, /*slotParity=*/1);

    auto reply = seq.MessageForSlot(1);
    REQUIRE(reply.has_value());
    REQUIRE(reply->call1 == "K1ABC");
    REQUIRE(reply->call2 == "W9XYZ");
    REQUIRE(reply->gridOrReport == "EN50");
    seq.NoteSent();

    // K1ABC sends their first report of me - no R yet.
    StandardMessageFields report;
    report.call1 = "W9XYZ";
    report.call2 = "K1ABC";
    report.gridOrReport = "-08";
    seq.OnDecode(report, /*decodeSnrDb=*/3.0);
    REQUIRE(seq.State() == Ft8TxState::SendingRogerReport);

    auto rogerReport = seq.MessageForSlot(1);
    REQUIRE(rogerReport.has_value());
    REQUIRE(rogerReport->ackR == true);
    REQUIRE(rogerReport->gridOrReport == "+03");
    seq.NoteSent();

    // K1ABC sends RRR.
    StandardMessageFields rrr;
    rrr.call1 = "W9XYZ";
    rrr.call2 = "K1ABC";
    rrr.gridOrReport = "RRR";
    seq.OnDecode(rrr, 1.0);
    REQUIRE(seq.State() == Ft8TxState::Sending73);

    auto seventyThree = seq.MessageForSlot(1);
    REQUIRE(seventyThree.has_value());
    REQUIRE(seventyThree->gridOrReport == "73");
}

TEST_CASE("Ft8TxSequencer ignores decodes not addressed to me", "[gui]") {
    Ft8TxSequencer seq("K1ABC", "FN20");
    seq.Start(Ft8TxState::CallingCq, "", std::nullopt, 0);

    StandardMessageFields other;
    other.call1 = "W9XYZ"; // addressed to someone else entirely
    other.call2 = "K1ABC";
    other.gridOrReport = "EN50";
    seq.OnDecode(other, -5.0);
    REQUIRE(seq.State() == Ft8TxState::CallingCq); // unchanged
}

TEST_CASE("Ft8TxSequencer ignores a decode from a station other than its current target", "[gui]") {
    Ft8TxSequencer seq("K1ABC", "FN20");
    seq.Start(Ft8TxState::SendingReport, "W9XYZ", 5, 0);

    StandardMessageFields fromSomeoneElse;
    fromSomeoneElse.call1 = "K1ABC";
    fromSomeoneElse.call2 = "N0CALL"; // not the station I'm actually working
    fromSomeoneElse.ackR = true;
    fromSomeoneElse.gridOrReport = "+01";
    seq.OnDecode(fromSomeoneElse, 1.0);
    REQUIRE(seq.State() == Ft8TxState::SendingReport); // unchanged - still waiting on W9XYZ
}

TEST_CASE("Ft8TxSequencer only offers a message on its own slot parity", "[gui]") {
    Ft8TxSequencer seq("K1ABC", "FN20");
    seq.Start(Ft8TxState::CallingCq, "", std::nullopt, /*slotParity=*/1);
    REQUIRE_FALSE(seq.MessageForSlot(0).has_value());
    REQUIRE(seq.MessageForSlot(1).has_value());
}

TEST_CASE("Ft8TxSequencer never times out while calling CQ", "[gui]") {
    Ft8TxSequencer seq("K1ABC", "FN20");
    seq.Start(Ft8TxState::CallingCq, "", std::nullopt, 0);
    for (int i = 0; i < Ft8TxSequencer::kMaxRepeatsBeforeTimeout * 3; ++i) seq.NoteSent();
    REQUIRE(seq.State() == Ft8TxState::CallingCq);
}

TEST_CASE("Ft8TxSequencer gives up and reverts to Idle if a QSO stalls mid-exchange", "[gui]") {
    Ft8TxSequencer seq("K1ABC", "FN20");
    seq.Start(Ft8TxState::SendingReport, "W9XYZ", 5, 0);
    for (int i = 0; i < Ft8TxSequencer::kMaxRepeatsBeforeTimeout - 1; ++i) {
        seq.NoteSent();
        REQUIRE(seq.State() == Ft8TxState::SendingReport); // not yet
    }
    seq.NoteSent();
    REQUIRE(seq.State() == Ft8TxState::Idle);
}

TEST_CASE("Ft8TxSequencer Stop() aborts to Idle immediately", "[gui]") {
    Ft8TxSequencer seq("K1ABC", "FN20");
    seq.Start(Ft8TxState::SendingRrr, "W9XYZ", std::nullopt, 0);
    seq.Stop();
    REQUIRE(seq.State() == Ft8TxState::Idle);
    REQUIRE(seq.TargetCall().empty());
    REQUIRE_FALSE(seq.MessageForSlot(0).has_value());
}

TEST_CASE("Ft8TxSequencer report formatting handles negative, positive and zero SNR", "[gui]") {
    Ft8TxSequencer seq("K1ABC", "FN20");

    StandardMessageFields reply;
    reply.call1 = "K1ABC";
    reply.call2 = "W9XYZ";
    reply.gridOrReport = "EN50";

    seq.Start(Ft8TxState::CallingCq, "", std::nullopt, 0);
    seq.OnDecode(reply, 0.4); // rounds to 0
    REQUIRE(seq.MessageForSlot(0)->gridOrReport == "+00");

    seq.Start(Ft8TxState::CallingCq, "", std::nullopt, 0);
    seq.OnDecode(reply, -15.6); // rounds to -16
    REQUIRE(seq.MessageForSlot(0)->gridOrReport == "-16");
}
