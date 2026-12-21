#include <catch2/catch_test_macros.hpp>

#include "hl2/wspr/wspr_message.hpp"

using namespace hl2::wspr;

TEST_CASE("PackWsprMessage / UnpackWsprMessage round-trip for a range of real callsign shapes", "[wspr]") {
    // Covers both padding cases G4JNT's own text names directly: a
    // 1-character prefix needing one leading space ("G4JNT" -> " G4JNT"),
    // and a 2-character prefix needing none ("GD4JNT" stays as-is) - plus
    // ordinary everyday US-style calls.
    for (const char* call : {"K1ABC", "W1AW", "G4JNT", "GD4JNT", "K9AN", "N0AX"}) {
        INFO("call " << call);
        WsprMessage msg;
        msg.callsign = call;
        msg.locator = "FN20";
        msg.powerDbm = 37;
        const auto packed = PackWsprMessage(msg);
        REQUIRE(packed.has_value());
        const auto unpacked = UnpackWsprMessage(*packed);
        REQUIRE(unpacked.has_value());
        CHECK(unpacked->callsign == call);
        CHECK(unpacked->locator == "FN20");
        CHECK(unpacked->powerDbm == 37);
    }
}

TEST_CASE("PackWsprMessage / UnpackWsprMessage round-trip for every grid locator and power level", "[wspr]") {
    for (const char* locator : {"FN20", "JO22", "AA00", "RR99", "IO90"}) {
        INFO("locator " << locator);
        WsprMessage msg;
        msg.callsign = "K1JT";
        msg.locator = locator;
        msg.powerDbm = 0;
        const auto packed = PackWsprMessage(msg);
        REQUIRE(packed.has_value());
        const auto unpacked = UnpackWsprMessage(*packed);
        REQUIRE(unpacked.has_value());
        CHECK(unpacked->locator == locator);
    }
    for (int power : {0, 3, 7, 10, 13, 17, 20, 37, 43, 60}) {
        INFO("power " << power);
        WsprMessage msg;
        msg.callsign = "K1JT";
        msg.locator = "FN20";
        msg.powerDbm = power;
        const auto packed = PackWsprMessage(msg);
        REQUIRE(packed.has_value());
        const auto unpacked = UnpackWsprMessage(*packed);
        REQUIRE(unpacked.has_value());
        CHECK(unpacked->powerDbm == power);
    }
}

TEST_CASE("PackWsprMessage rejects malformed input instead of silently miscoding it", "[wspr]") {
    auto make = [](const char* call, const char* loc, int pwr) {
        WsprMessage m;
        m.callsign = call;
        m.locator = loc;
        m.powerDbm = pwr;
        return m;
    };
    CHECK(!PackWsprMessage(make("", "FN20", 37)).has_value());
    CHECK(!PackWsprMessage(make("K1ABC", "FN2", 37)).has_value());       // locator too short
    CHECK(!PackWsprMessage(make("K1ABC", "ZZ99", 37)).has_value());      // letters out of A-R range
    CHECK(!PackWsprMessage(make("K1ABC", "FN20", -1)).has_value());      // power out of range
    CHECK(!PackWsprMessage(make("K1ABC", "FN20", 61)).has_value());
    CHECK(!PackWsprMessage(make("4X1AB", "FN20", 37)).has_value());      // digit-in-prefix shape not supported here
    CHECK(!PackWsprMessage(make("TOOLONGCALL", "FN20", 37)).has_value());
}

TEST_CASE("UnpackWsprMessage rejects a payload whose power sub-field marks it as a non-standard message", "[wspr]") {
    // Bit 28 of the 50-bit payload is the MSB of the 22-bit locator+power
    // field M; M's own top bit (within the 7-bit power sub-field, i.e.
    // overall bit 28+15=43) is the "+64" marker PackWsprMessage always
    // sets for a standard message (see its own remarks) - clearing it here
    // simulates a non-standard-format message this module doesn't support.
    WsprMessage msg;
    msg.callsign = "K1JT";
    msg.locator = "FN20";
    msg.powerDbm = 37;
    auto bits = PackWsprMessage(msg);
    REQUIRE(bits.has_value());
    (*bits)[43] = false;
    CHECK(!UnpackWsprMessage(*bits).has_value());
}
