#include <catch2/catch_test_macros.hpp>

#include "hl2/hardware/juma_line_parser.hpp"

using namespace hl2::hardware;

namespace {
// 13 colon-delimited
// fields in the real bench-confirmed order (see JumaStatus's own
// remarks).
std::string Frame(const std::string& op = "O", const std::string& f1 = "M", const std::string& f2 = "R",
                   const std::string& f3 = "C", const std::string& band = "5", const std::string& gain = "2",
                   const std::string& swr = "1.5", const std::string& volts = "13.8", const std::string& current = "8.2",
                   const std::string& fwd = "95.0", const std::string& temp = "42.0", const std::string& fan = "1",
                   const std::string& txrx = "R") {
    return op + ":" + f1 + ":" + f2 + ":" + f3 + ":" + band + ":" + gain + ":" + swr + ":" + volts + ":" + current +
           ":" + fwd + ":" + temp + ":" + fan + ":" + txrx;
}
} // namespace

TEST_CASE("JumaLineParser parses a real full status frame", "[hardware][amplifier]") {
    JumaLineParser parser;
    // Debounce needs 2 consecutive readings before Band/Gain commit -
    // see this class's own remarks.
    parser.ParseLine(Frame());
    REQUIRE(parser.ParseLine(Frame()) == true);
    const auto& s = parser.Current();
    REQUIRE(s.Operate == true);
    REQUIRE(s.Band == 5);
    REQUIRE(s.Gain == 2);
    REQUIRE(s.Swr == 1.5);
    REQUIRE(s.SupplyVolts.has_value());
    REQUIRE(*s.SupplyVolts == 13.8);
    REQUIRE(s.CurrentAmps.has_value());
    REQUIRE(*s.CurrentAmps == 8.2);
    REQUIRE(s.ForwardPowerWatts == 95.0);
    REQUIRE(s.PaTemperatureC.has_value());
    REQUIRE(*s.PaTemperatureC == 42.0);
    REQUIRE(s.FanSpeed == 1);
    REQUIRE(s.Tx == false);
}

TEST_CASE("JumaLineParser rejects a line with fewer than 13 fields", "[hardware][amplifier]") {
    JumaLineParser parser;
    REQUIRE(parser.ParseLine("O:M:R:C:5") == false);
}

TEST_CASE("JumaLineParser operate field: plain S is standby", "[hardware][amplifier]") {
    JumaLineParser parser;
    parser.ParseLine(Frame("S"));
    REQUIRE(parser.Current().Operate == false);
}

TEST_CASE("JumaLineParser operate field containing both O and S is treated as false", "[hardware][amplifier]") {
    JumaLineParser parser;
    parser.ParseLine(Frame("OS"));
    REQUIRE(parser.Current().Operate == false);
}

TEST_CASE("JumaLineParser SWR of zero falls back to 1.0", "[hardware][amplifier]") {
    JumaLineParser parser;
    parser.ParseLine(Frame("O", "M", "R", "C", "5", "2", "0"));
    REQUIRE(parser.Current().Swr == 1.0);
}

TEST_CASE("JumaLineParser SWR that fails to parse falls back to 1.0", "[hardware][amplifier]") {
    JumaLineParser parser;
    parser.ParseLine(Frame("O", "M", "R", "C", "5", "2", "garbage"));
    REQUIRE(parser.Current().Swr == 1.0);
}

TEST_CASE("JumaLineParser forward power defaults to 0.0 (not null) when unparsable", "[hardware][amplifier]") {
    JumaLineParser parser;
    parser.ParseLine(Frame("O", "M", "R", "C", "5", "2", "1.5", "13.8", "8.2", "garbage"));
    REQUIRE(parser.Current().ForwardPowerWatts == 0.0);
}

TEST_CASE("JumaLineParser supply volts/current/temp are nullopt (not 0) when unparsable", "[hardware][amplifier]") {
    JumaLineParser parser;
    parser.ParseLine(Frame("O", "M", "R", "C", "5", "2", "1.5", "", "", "95.0", ""));
    REQUIRE_FALSE(parser.Current().SupplyVolts.has_value());
    REQUIRE_FALSE(parser.Current().CurrentAmps.has_value());
    REQUIRE_FALSE(parser.Current().PaTemperatureC.has_value());
}

TEST_CASE("JumaLineParser Band/Gain: a single transient differing reading is ignored", "[hardware][amplifier]") {
    JumaLineParser parser;
    parser.ParseLine(Frame("O", "M", "R", "C", "5", "2")); // committed pending after 2 identical reads below
    parser.ParseLine(Frame("O", "M", "R", "C", "5", "2"));
    REQUIRE(parser.Current().Band == 5);
    parser.ParseLine(Frame("O", "M", "R", "C", "9", "2")); // one differing reading
    REQUIRE(parser.Current().Band == 5); // NOT committed yet
}

TEST_CASE("JumaLineParser Band/Gain: two consecutive transient readings commit", "[hardware][amplifier]") {
    JumaLineParser parser;
    parser.ParseLine(Frame("O", "M", "R", "C", "5", "2"));
    parser.ParseLine(Frame("O", "M", "R", "C", "5", "2")); // Band=5 committed
    parser.ParseLine(Frame("O", "M", "R", "C", "9", "2"));
    parser.ParseLine(Frame("O", "M", "R", "C", "9", "2")); // 9 read twice in a row
    REQUIRE(parser.Current().Band == 9);
}

TEST_CASE("JumaLineParser Band/Gain: reverting to the committed value resets the pending count", "[hardware][amplifier]") {
    JumaLineParser parser;
    parser.ParseLine(Frame("O", "M", "R", "C", "5", "2"));
    parser.ParseLine(Frame("O", "M", "R", "C", "5", "2")); // Band=5 committed
    parser.ParseLine(Frame("O", "M", "R", "C", "9", "2")); // transient
    parser.ParseLine(Frame("O", "M", "R", "C", "5", "2")); // reverts to committed - resets pending
    parser.ParseLine(Frame("O", "M", "R", "C", "9", "2")); // transient again - should NOT commit (pending was reset)
    REQUIRE(parser.Current().Band == 5);
}

TEST_CASE("JumaLineParser TX/RX field", "[hardware][amplifier]") {
    JumaLineParser txParser, rxParser;
    txParser.ParseLine(Frame("O", "M", "R", "C", "5", "2", "1.5", "13.8", "8.2", "95.0", "42.0", "1", "T"));
    REQUIRE(txParser.Current().Tx == true);
    rxParser.ParseLine(Frame("O", "M", "R", "C", "5", "2", "1.5", "13.8", "8.2", "95.0", "42.0", "1", "R"));
    REQUIRE(rxParser.Current().Tx == false);
}

TEST_CASE("JumaLineParser cleans embedded control characters mid-field", "[hardware][amplifier]") {
    JumaLineParser parser;
    REQUIRE(parser.ParseLine(Frame("O", "M", "R", "C", "5", "2", "1.5\r", "13.8", "8.2", "95.0", "42.0", "1", "R")) == true);
    REQUIRE(parser.Current().Swr == 1.5);
}

TEST_CASE("JumaLineParser Band: out-of-range or unparsable readings are ignored", "[hardware][amplifier]") {
    JumaLineParser parser;
    parser.ParseLine(Frame("O", "M", "R", "C", "5", "2"));
    parser.ParseLine(Frame("O", "M", "R", "C", "5", "2")); // Band=5 committed
    parser.ParseLine(Frame("O", "M", "R", "C", "x", "2"));
    parser.ParseLine(Frame("O", "M", "R", "C", "x", "2"));
    parser.ParseLine(Frame("O", "M", "R", "C", "99", "2"));
    parser.ParseLine(Frame("O", "M", "R", "C", "99", "2"));
    REQUIRE(parser.Current().Band == 5);
}

TEST_CASE("JumaLineParser Band: while transmitting a change needs four agreeing readings", "[hardware][amplifier]") {
    JumaLineParser parser;
    parser.ParseLine(Frame("O", "M", "R", "C", "5", "2"));
    parser.ParseLine(Frame("O", "M", "R", "C", "5", "2")); // Band=5 committed
    for (int i = 0; i < 3; ++i) parser.ParseLine(Frame("O", "M", "R", "C", "9", "2", "1.5", "13.8", "8.2", "95.0", "42.0", "1", "T"));
    REQUIRE(parser.Current().Band == 5); // three transmit-time readings are not enough
    parser.ParseLine(Frame("O", "M", "R", "C", "9", "2", "1.5", "13.8", "8.2", "95.0", "42.0", "1", "T"));
    REQUIRE(parser.Current().Band == 9);
}
