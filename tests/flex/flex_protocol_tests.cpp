#include <catch2/catch_test_macros.hpp>

#include "hl2/flex/flex_protocol.hpp"

using namespace hl2::flex;
using namespace std::string_literals;

// These packets and lines are made up from the protocol's description, not captured from a radio.

TEST_CASE("A discovery broadcast is read", "[flex]") {
    const auto radio = ParseDiscovery(
        "model=FLEX-6400 serial=1234-5678-6400-0001 version=4.1.5 nickname=Shack callsign=GI0XYZ ip=192.168.1.50 port=4992 status=Available");
    REQUIRE(radio.has_value());
    CHECK(radio->model == "FLEX-6400");
    CHECK(radio->serial == "1234-5678-6400-0001");
    CHECK(radio->nickname == "Shack");
    CHECK(radio->callsign == "GI0XYZ");
    CHECK(radio->ip == "192.168.1.50");
    CHECK(radio->port == 4992);
    CHECK_FALSE(radio->inUse);
}

TEST_CASE("A binary header in front of the text is ignored", "[flex]") {
    const std::string packet = "\x38\x50\x00\x20\x00\x00\x08\x00\x00\x00\x1c\x2d\x53\x4c\xff\xff\x00\x00\x00\x00"s +
                               "discovery_protocol_version=3.0.0.2 model=FLEX-8600 serial=42 inuse=1\0\0"s;
    const auto radio = ParseDiscovery(packet);
    REQUIRE(radio.has_value());
    CHECK(radio->model == "FLEX-8600");
    CHECK(radio->serial == "42");
    CHECK(radio->inUse);
    CHECK(radio->port == kCommandPort);
}

TEST_CASE("Other broadcasts on the port are not radios", "[flex]") {
    CHECK_FALSE(ParseDiscovery("").has_value());
    CHECK_FALSE(ParseDiscovery("hello world").has_value());
    CHECK_FALSE(ParseDiscovery("model=FLEX-6400 port=99999").has_value());
    const auto odd = ParseDiscovery("serial=1 port=99999 =nokey");
    REQUIRE(odd.has_value());
    CHECK(odd->port == kCommandPort);
}

TEST_CASE("A space inside a value arrives as 0x7f", "[flex]") {
    const auto radio = ParseDiscovery("serial=1 nickname=Back\x7f" "bedroom");
    REQUIRE(radio.has_value());
    CHECK(radio->nickname == "Back bedroom");
}

TEST_CASE("A command is one numbered line", "[flex]") {
    CHECK(Command(1, "sub slice all") == "C1|sub slice all\n");
    CHECK(Command(7, "client station a\r\nC8|xmit 1") == "C7|client station aC8|xmit 1\n");
}

TEST_CASE("Lines from the radio are sorted out", "[flex]") {
    CHECK(ParseLine("V1.4.0.0").kind == LineKind::Version);
    CHECK(ParseLine("V1.4.0.0").text == "1.4.0.0");
    CHECK(ParseLine("H4A3F12C9").handle == 0x4A3F12C9);

    const Line ok = ParseLine("R12|0|0x40000000");
    CHECK(ok.kind == LineKind::Response);
    CHECK(ok.sequence == 12);
    CHECK(ok.code == 0);
    CHECK(ok.text == "0x40000000");
    CHECK(ParseLine("R2|50001001|No Such Object").code == 0x50001001);
    CHECK(ParseLine("R3|F3000001|").code == 0xF3000001);

    const Line slice = ParseLine("S4A3F12C9|slice 0 RF_frequency=14.074000 mode=DIGU");
    CHECK(slice.kind == LineKind::Status);
    CHECK(slice.object == "slice 0");
    CHECK(slice.fields.at("rf_frequency") == "14.074000");
    CHECK(slice.fields.at("mode") == "DIGU");
    CHECK(ParseLine("S0|display pan 0x40000000 center=14.1 bandwidth=0.2").object == "display pan 0x40000000");
    CHECK(ParseLine("S0|radio").object == "radio");

    const Line message = ParseLine("M10000001|Client connected");
    CHECK(message.kind == LineKind::Message);
    CHECK(message.text == "Client connected");
}

TEST_CASE("Damaged lines are kept as unknown", "[flex]") {
    for (const char* line : {"", "H", "Hxyz", "R|0|", "R1", "Rone|0|", "S|a=1", "Snothex|a=1", "Q123"}) {
        INFO(line);
        CHECK(ParseLine(line).kind == LineKind::Unknown);
    }
}

TEST_CASE("Lines are rebuilt from however the bytes arrive", "[flex]") {
    LineBuffer buffer;
    CHECK(buffer.Add("V1.4").empty());
    CHECK(buffer.Add(".0.0\r\nH1\nR1|0|") == std::vector<std::string>{"V1.4.0.0", "H1"});
    CHECK(buffer.Add("\n\n") == std::vector<std::string>{"R1|0|"});
    CHECK(buffer.Add(std::string(70000, 'x')).empty());
    CHECK(buffer.Add("still the long one\nH2\n") == std::vector<std::string>{"H2"});
}
