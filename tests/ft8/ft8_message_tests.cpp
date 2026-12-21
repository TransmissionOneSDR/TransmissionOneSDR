#include <catch2/catch_test_macros.hpp>

#include "hl2/ft8/ft8_message.hpp"

using namespace hl2::ft8;

namespace {
StandardMessageFields MakeFields(std::string call1, std::string call2, std::string gridOrReport,
                                  bool call1SlashR = false, bool call2SlashR = false, bool ackR = false) {
    StandardMessageFields f;
    f.call1 = std::move(call1);
    f.call2 = std::move(call2);
    f.gridOrReport = std::move(gridOrReport);
    f.call1SlashR = call1SlashR;
    f.call2SlashR = call2SlashR;
    f.ackR = ackR;
    return f;
}
} // namespace

// Expected c28/g15 values below come from a disposable, non-shipped oracle
// (same convention as ft8_crc_tests.cpp): a Python replica of the reference
// archive's grid4_to_g15.f90 (byte-for-byte, used as given) and a corrected
// replica of std_call_to_c28.f90's arithmetic (see ft8_message.cpp's own
// derivation note for why the literal program breaks on short calls). The
// known value for CQ/DE/QRZ (0/1/2) and the g15 base offset come straight
// from the QEX paper's own printed Table 7, not derived.
TEST_CASE("PackStandardMessage matches known c28/g15 values from the protocol spec", "[ft8]") {
    SECTION("CQ K1JT FN20 (the QEX paper's own worked QSO example, Tx6)") {
        const auto bits = PackStandardMessage(MakeFields("CQ", "K1JT", "FN20"));
        REQUIRE(bits.has_value());
        // c28(call1)=2 ("CQ", Table 7), c28(call2)=10222009 (derived), g15=10320.
        std::array<bool, 77> expected{};
        auto set28 = [&](int start, uint32_t v) { for (int i = 0; i < 28; ++i) expected[start + i] = ((v >> (27 - i)) & 1) != 0; };
        auto set15 = [&](int start, uint32_t v) { for (int i = 0; i < 15; ++i) expected[start + i] = ((v >> (14 - i)) & 1) != 0; };
        set28(0, 2);
        set28(29, 10222009);
        set15(59, 10320);
        expected[76] = true; // i3 = 1 -> 001
        CHECK(*bits == expected);
    }

    SECTION("DE/QRZ/CQ bare tokens occupy exactly c28 = 0/1/2") {
        auto c28Of = [](const std::array<bool, 77>& bits) {
            uint32_t v = 0;
            for (int i = 0; i < 28; ++i) v = (v << 1) | (bits[static_cast<size_t>(i)] ? 1u : 0u);
            return v;
        };
        CHECK(c28Of(*PackStandardMessage(MakeFields("DE", "K1ABC", ""))) == 0);
        CHECK(c28Of(*PackStandardMessage(MakeFields("QRZ", "K1ABC", ""))) == 1);
        CHECK(c28Of(*PackStandardMessage(MakeFields("CQ", "K1ABC", ""))) == 2);
    }
}

TEST_CASE("PackStandardMessage / UnpackStandardMessage round-trip for a range of real-world calls", "[ft8]") {
    // Includes calls whose suffix is shorter than 3 letters (W1AW, K9AN,
    // K1JT) - the case where a naive whole-string right-justify of the
    // reference program misplaces the digit (see derivation note).
    for (const char* call : {"K1ABC", "W1AW", "W9XYZ", "K9AN", "K1JT", "WA1ABC", "G4ABC", "PA9XYZ", "4X1AB"}) {
        INFO("call " << call);
        const auto bits = PackStandardMessage(MakeFields(call, "W1AW", "FN20"));
        REQUIRE(bits.has_value());
        const auto fields = UnpackStandardMessage(*bits);
        REQUIRE(fields.has_value());
        CHECK(fields->call1 == call);
        CHECK(fields->call2 == "W1AW");
        CHECK(fields->gridOrReport == "FN20");
    }
}

TEST_CASE("PackStandardMessage / UnpackStandardMessage round-trip for every grid/report/flag variant", "[ft8]") {
    SECTION("grid") {
        const auto bits = PackStandardMessage(MakeFields("K1ABC", "W9XYZ", "EN37", true, true, true));
        REQUIRE(bits.has_value());
        const auto fields = UnpackStandardMessage(*bits);
        REQUIRE(fields.has_value());
        CHECK(fields->call1SlashR);
        CHECK(fields->call2SlashR);
        CHECK(fields->ackR);
        CHECK(fields->gridOrReport == "EN37");
    }
    SECTION("negative report") {
        const auto fields = UnpackStandardMessage(*PackStandardMessage(MakeFields("K9AN", "K1JT", "-10")));
        REQUIRE(fields.has_value());
        CHECK(fields->gridOrReport == "-10");
    }
    SECTION("positive report, zero-padded") {
        const auto fields = UnpackStandardMessage(*PackStandardMessage(MakeFields("K9AN", "K1JT", "+02")));
        REQUIRE(fields.has_value());
        CHECK(fields->gridOrReport == "+02");
    }
    for (const char* word : {"", "RRR", "RR73", "73"}) {
        INFO("word " << word);
        const auto fields = UnpackStandardMessage(*PackStandardMessage(MakeFields("K9AN", "K1JT", word)));
        REQUIRE(fields.has_value());
        CHECK(fields->gridOrReport == word);
    }
}

TEST_CASE("PackStandardMessage rejects malformed input instead of silently miscoding it", "[ft8]") {
    CHECK(!PackStandardMessage(MakeFields("", "W1AW", "FN20")).has_value());
    CHECK(!PackStandardMessage(MakeFields("TOOLONGCALL", "W1AW", "FN20")).has_value());
    CHECK(!PackStandardMessage(MakeFields("K1ABC", "W1AW", "ZZ99")).has_value()); // letters out of A-R range
    CHECK(!PackStandardMessage(MakeFields("K1ABC", "W1AW", "+100")).has_value()); // report out of -30..99
    CHECK(!PackStandardMessage(MakeFields("K1ABC", "W1AW", "-31")).has_value());
    CHECK(!PackStandardMessage(MakeFields("K1ABC/R", "W1AW", "FN20")).has_value()); // use call1SlashR instead
    CHECK(!PackStandardMessage(MakeFields("12345", "W1AW", "FN20")).has_value()); // no letter in prefix
}

TEST_CASE("UnpackStandardMessage rejects a payload whose i3 tag isn't 1", "[ft8]") {
    std::array<bool, 77> bits{};
    bits[76] = false; // i3 = 0
    CHECK(!UnpackStandardMessage(bits).has_value());
}

TEST_CASE("Long (11 m) call signs: CQ, reply, report and sign-off survive the round trip", "[ft8]") {
    const auto trip = [](const StandardMessageFields& in) {
        const auto bits = PackStandardMessage(in);
        REQUIRE(bits.has_value());
        const auto out = UnpackStandardMessage(*bits);
        REQUIRE(out.has_value());
        return *out;
    };
    auto f = trip(MakeFields("CQ", "68CT080", "IO91"));
    CHECK(f.call1 == "CQ");
    CHECK(f.call2 == "68CT080");
    CHECK(f.gridOrReport.empty()); // no room for a grid
    for (const char* word : {"", "RRR", "RR73", "73"}) {
        f = trip(MakeFields("26AT715", "68CT080", word));
        CHECK(f.call1 == "26AT715");
        CHECK(f.call2 == "68CT080");
        CHECK(f.gridOrReport == word);
    }
    f = trip(MakeFields("26AT715", "68CT080", "-12")); // both hashed in an ordinary message
    CHECK(f.call1 == "26AT715");
    CHECK(f.call2 == "68CT080");
    CHECK(f.gridOrReport == "-12");
    f = trip(MakeFields("K1ABC", "68CT080", "73"));
    CHECK(f.call1 == "K1ABC");
    CHECK(f.call2 == "68CT080");
    f = trip(MakeFields("68CT080", "K1ABC", "RR73"));
    CHECK(f.call1 == "68CT080");
    CHECK(f.call2 == "K1ABC");
}

TEST_CASE("A long call may be sent on 11 m or with a slash, not as a typo on a ham band", "[ft8]") {
    CHECK(CallAllowedOn("68CT080", 27'265'000));
    CHECK_FALSE(CallAllowedOn("68CT080", 14'074'000));
    CHECK_FALSE(CallAllowedOn("K1ABCD", 14'074'000));
    CHECK(CallAllowedOn("K1ABC", 14'074'000));
    CHECK(CallAllowedOn("PJ4/K1ABC", 14'074'000));
    CHECK(CallAllowedOn("CQ", 14'074'000));
}
