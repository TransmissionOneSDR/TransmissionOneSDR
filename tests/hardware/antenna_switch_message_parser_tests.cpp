#include <catch2/catch_test_macros.hpp>

#include "hl2/hardware/antenna_switch_message_parser.hpp"

using namespace hl2::hardware;

TEST_CASE("AntennaSwitchMessageParser defaults to 4 unnamed off ports before any message", "[hardware][antenna]") {
    AntennaSwitchMessageParser parser;
    REQUIRE(parser.Current().States.size() == 4);
    for (bool s : parser.Current().States) REQUIRE(s == false);
    REQUIRE(parser.Current().Auto == false);
}

TEST_CASE("AntennaSwitchMessageParser parses a full real status message", "[hardware][antenna]") {
    AntennaSwitchMessageParser parser;
    const QString msg = R"({"auto":true,"states":[true,false,false,true],)"
                        R"("names":["Beam","Dipole","Vertical","Long Wire"],)"
                        R"("bands":["20-10m","80-40m","---","160m"],)"
                        R"("ssid":"MyWiFi","rssi":-52})";
    REQUIRE(parser.ParseMessage(msg) == true);
    const auto& s = parser.Current();
    REQUIRE(s.Auto == true);
    REQUIRE(s.States == std::vector<bool>{true, false, false, true});
    REQUIRE(s.Names[0] == "Beam");
    REQUIRE(s.Bands[3] == "160m");
    REQUIRE(s.Ssid == "MyWiFi");
    REQUIRE(s.Rssi == -52);
}

TEST_CASE("AntennaSwitchMessageParser applies a single-index update within the current port count", "[hardware][antenna]") {
    AntennaSwitchMessageParser parser;
    parser.ParseMessage(R"({"states":[true,false,false,false]})");
    REQUIRE(parser.ParseMessage(R"({"active":2})") == true);
    REQUIRE(parser.Current().States == std::vector<bool>{false, false, true, false});
}

TEST_CASE("AntennaSwitchMessageParser grows the states array for an out-of-range single-index update", "[hardware][antenna]") {
    AntennaSwitchMessageParser parser; // starts at the default 4-port size
    REQUIRE(parser.ParseMessage(R"({"active":5})") == true);
    REQUIRE(parser.Current().States.size() == 6);
    REQUIRE(parser.Current().States[5] == true);
    for (size_t i = 0; i < 5; i++) REQUIRE(parser.Current().States[i] == false);
}

TEST_CASE("AntennaSwitchMessageParser accepts port and selected as single-index key aliases", "[hardware][antenna]") {
    AntennaSwitchMessageParser p1, p2;
    REQUIRE(p1.ParseMessage(R"({"port":1})") == true);
    REQUIRE(p1.Current().States[1] == true);
    REQUIRE(p2.ParseMessage(R"({"selected":3})") == true);
    REQUIRE(p2.Current().States[3] == true);
}

TEST_CASE("AntennaSwitchMessageParser accumulates partial updates rather than resetting state", "[hardware][antenna]") {
    AntennaSwitchMessageParser parser;
    parser.ParseMessage(R"({"states":[true,false],"names":["A","B"]})");
    REQUIRE(parser.ParseMessage(R"({"auto":true})") == true);
    // names/states from the earlier message must still be present.
    REQUIRE(parser.Current().Names[0] == "A");
    REQUIRE(parser.Current().States[0] == true);
    REQUIRE(parser.Current().Auto == true);
}

TEST_CASE("AntennaSwitchMessageParser coerces auto from numbers and strings, not just JSON bools", "[hardware][antenna]") {
    AntennaSwitchMessageParser p1, p2, p3, p4;
    REQUIRE(p1.ParseMessage(R"({"auto":1})") == true);
    REQUIRE(p1.Current().Auto == true);
    REQUIRE(p2.ParseMessage(R"({"auto":0})") == true);
    REQUIRE(p2.Current().Auto == false);
    REQUIRE(p3.ParseMessage(R"({"auto":"true"})") == true);
    REQUIRE(p3.Current().Auto == true);
    REQUIRE(p4.ParseMessage(R"({"auto":"on"})") == true);
    REQUIRE(p4.Current().Auto == true);
}

TEST_CASE("AntennaSwitchMessageParser returns false for unrecognized or garbage messages", "[hardware][antenna]") {
    AntennaSwitchMessageParser parser;
    REQUIRE(parser.ParseMessage("not json at all") == false);
    REQUIRE(parser.ParseMessage("{}") == false);
    REQUIRE(parser.ParseMessage("[1,2,3]") == false); // a JSON array, not an object
}

TEST_CASE("AntennaSwitchMessageParser handles multiple newline-batched JSON objects in one frame", "[hardware][antenna]") {
    AntennaSwitchMessageParser parser;
    const QString batched = QString(R"({"auto":true})") + "\r\n" + R"({"rssi":-40})";
    REQUIRE(parser.ParseMessage(batched) == true);
    REQUIRE(parser.Current().Auto == true);
    REQUIRE(parser.Current().Rssi == -40);
}
