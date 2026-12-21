#include <catch2/catch_test_macros.hpp>

#include "hl2/hardware/atr1000_message_parser.hpp"

using namespace hl2::hardware;

TEST_CASE("Atr1000MessageParser defaults to no reading and idle before any message", "[hardware][atr1000]") {
    Atr1000MessageParser parser;
    REQUIRE(parser.Meter().HasTunerForwardPowerW == false);
    REQUIRE(parser.Meter().HasTunerSwr == false);
    REQUIRE(parser.TuneState().Running == false);
}

TEST_CASE("Atr1000MessageParser parses a real tuner_meter push with numeric fwd/swr", "[hardware][atr1000]") {
    Atr1000MessageParser parser;
    const QString msg = R"({"cmd":"tuner_meter","data":{"fwd":85,"swr":1.4}})";
    REQUIRE(parser.ParseMessage(msg) == Atr1000MessageKind::Meter);
    const auto& m = parser.Meter();
    REQUIRE(m.HasTunerForwardPowerW == true);
    REQUIRE(m.TunerForwardPowerW == 85.0);
    REQUIRE(m.HasTunerSwr == true);
    REQUIRE(m.TunerSwr == 1.4);
}

TEST_CASE("Atr1000MessageParser parses swr arriving as a JSON string, not just a number", "[hardware][atr1000]") {
    // Real bridge quirk, confirmed from ATR_Control.exe's own bundled web
    // UI (updateTunerMeter's own String(tunerRuntime.swr).trim() handling).
    Atr1000MessageParser parser;
    const QString msg = R"({"cmd":"tuner_meter","data":{"fwd":12,"swr":"1.75"}})";
    REQUIRE(parser.ParseMessage(msg) == Atr1000MessageKind::Meter);
    REQUIRE(parser.Meter().TunerSwr == 1.75);
}

TEST_CASE("Atr1000MessageParser tuner_meter is a full-state push, not a partial delta", "[hardware][atr1000]") {
    Atr1000MessageParser parser;
    parser.ParseMessage(R"({"cmd":"tuner_meter","data":{"fwd":50,"swr":1.2}})");
    REQUIRE(parser.Meter().HasTunerForwardPowerW == true);

    // Next frame omits fwd entirely - matches the real bridge reverting to
    // "no reading" for that field rather than this parser preserving the
    // previous value (see ParseMessage's own .cpp remarks).
    REQUIRE(parser.ParseMessage(R"({"cmd":"tuner_meter","data":{"swr":1.3}})") == Atr1000MessageKind::Meter);
    REQUIRE(parser.Meter().HasTunerForwardPowerW == false);
    REQUIRE(parser.Meter().HasTunerSwr == true);
    REQUIRE(parser.Meter().TunerSwr == 1.3);
}

TEST_CASE("Atr1000MessageParser treats an empty tuner_meter data object as no reading", "[hardware][atr1000]") {
    Atr1000MessageParser parser;
    REQUIRE(parser.ParseMessage(R"({"cmd":"tuner_meter","data":{}})") == Atr1000MessageKind::Meter);
    REQUIRE(parser.Meter().HasTunerForwardPowerW == false);
    REQUIRE(parser.Meter().HasTunerSwr == false);
}

TEST_CASE("Atr1000MessageParser ignores an unparseable swr string rather than crashing", "[hardware][atr1000]") {
    Atr1000MessageParser parser;
    REQUIRE(parser.ParseMessage(R"({"cmd":"tuner_meter","data":{"swr":"--"}})") == Atr1000MessageKind::Meter);
    REQUIRE(parser.Meter().HasTunerSwr == false);
}

TEST_CASE("Atr1000MessageParser applies startQuickTune/stopQuickTune responses", "[hardware][atr1000]") {
    // Corrected 2026-08-31 - quickTune/stopQuickTune/quick_tune_state is the
    // real single-button "tune now" command family this app's StartTune()/
    // StopTune() actually send (see Atr1000Controller's own header remarks
    // for why the earlier startOneKeyTune-family names were wrong: that's a
    // different, multi-frequency batch-tune wizard feature).
    Atr1000MessageParser p1, p2;
    REQUIRE(p1.ParseMessage(R"({"cmd":"startQuickTune","success":true,"data":{"running":true}})") ==
            Atr1000MessageKind::TuneState);
    REQUIRE(p1.TuneState().Running == true);
    REQUIRE(p2.ParseMessage(R"({"cmd":"stopQuickTune","success":true,"data":{"running":false}})") ==
            Atr1000MessageKind::TuneState);
    REQUIRE(p2.TuneState().Running == false);
}

TEST_CASE("Atr1000MessageParser applies a successful quickTune response", "[hardware][atr1000]") {
    Atr1000MessageParser parser;
    const QString msg = R"({"cmd":"quickTune","success":true,"data":{"running":true}})";
    REQUIRE(parser.ParseMessage(msg) == Atr1000MessageKind::TuneState);
    REQUIRE(parser.TuneState().Running == true);
}

TEST_CASE("Atr1000MessageParser applies an unsolicited quick_tune_state push", "[hardware][atr1000]") {
    Atr1000MessageParser parser;
    REQUIRE(parser.ParseMessage(R"({"cmd":"quick_tune_state","data":{"running":true}})") ==
            Atr1000MessageKind::TuneState);
    REQUIRE(parser.TuneState().Running == true);
}

TEST_CASE("Atr1000MessageParser ignores a failed tune-state response, keeping the last-known state", "[hardware][atr1000]") {
    Atr1000MessageParser parser;
    parser.ParseMessage(R"({"cmd":"quickTune","success":true,"data":{"running":true}})");
    REQUIRE(parser.TuneState().Running == true);

    REQUIRE(parser.ParseMessage(R"({"cmd":"quickTune","success":false,"error":"busy"})") ==
            Atr1000MessageKind::Unrecognized);
    REQUIRE(parser.TuneState().Running == true); // unchanged
}

TEST_CASE("Atr1000MessageParser coerces running from numbers and strings, not just JSON bools", "[hardware][atr1000]") {
    Atr1000MessageParser p1, p2, p3;
    REQUIRE(p1.ParseMessage(R"({"cmd":"quick_tune_state","data":{"running":1}})") == Atr1000MessageKind::TuneState);
    REQUIRE(p1.TuneState().Running == true);
    REQUIRE(p2.ParseMessage(R"({"cmd":"quick_tune_state","data":{"running":0}})") == Atr1000MessageKind::TuneState);
    REQUIRE(p2.TuneState().Running == false);
    REQUIRE(p3.ParseMessage(R"({"cmd":"quick_tune_state","data":{"running":"true"}})") == Atr1000MessageKind::TuneState);
    REQUIRE(p3.TuneState().Running == true);
}

TEST_CASE("Atr1000MessageParser returns Unrecognized for a command it doesn't track state for", "[hardware][atr1000]") {
    Atr1000MessageParser parser;
    // getTunerList - a real command this app sends (protocol parity, see
    // Atr1000Controller's own remarks) but never parses the response of.
    REQUIRE(parser.ParseMessage(R"({"cmd":"getTunerList","success":true,"data":[{"name":"ATR-1000"}]})") ==
            Atr1000MessageKind::Unrecognized);
}

TEST_CASE("Atr1000MessageParser returns Unrecognized for garbage or non-object frames", "[hardware][atr1000]") {
    Atr1000MessageParser parser;
    REQUIRE(parser.ParseMessage("not json at all") == Atr1000MessageKind::Unrecognized);
    REQUIRE(parser.ParseMessage("{}") == Atr1000MessageKind::Unrecognized);
    REQUIRE(parser.ParseMessage("[1,2,3]") == Atr1000MessageKind::Unrecognized);
    REQUIRE(parser.ParseMessage(R"({"cmd":""})") == Atr1000MessageKind::Unrecognized);
}
