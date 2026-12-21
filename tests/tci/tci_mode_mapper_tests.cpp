#include <catch2/catch_test_macros.hpp>

#include "hl2/tci/tci_mode_mapper.hpp"

using namespace hl2::tci;
using hl2::wdsp::RxMode;

// Mapping verified directly against real TCI client behaviour - see
// tci_mode_mapper.hpp's own remarks for the specific findings this locks
// in.

TEST_CASE("ToTciString matches the TCI protocol's real 10-mode set", "[tci]") {
    REQUIRE(ToTciString(RxMode::Lsb) == "LSB");
    REQUIRE(ToTciString(RxMode::Usb) == "USB");
    REQUIRE(ToTciString(RxMode::Dsb) == "DSB");
    REQUIRE(ToTciString(RxMode::CwL) == "CWL");
    REQUIRE(ToTciString(RxMode::CwU) == "CWU");
    REQUIRE(ToTciString(RxMode::Am) == "AM");
    REQUIRE(ToTciString(RxMode::DigU) == "DIGU");
    REQUIRE(ToTciString(RxMode::DigL) == "DIGL");
    REQUIRE(ToTciString(RxMode::Sam) == "SAM");
}

TEST_CASE("ToTciString(Fm) is always FM, never NFM - the real outbound convention", "[tci]") {
    // "FM" is always emitted outbound - "NFM" is only ever accepted inbound, never sent.
    REQUIRE(ToTciString(RxMode::Fm) == "FM");
}

TEST_CASE("ToTciString returns nullopt for modes the TCI protocol never exposes", "[tci]") {
    // Spec/Drm/Wbfm have no TCI modulation-string representation at all -
    // deliberately not fabricated here (see this file's own header remarks
    // on why a prior implementation's invented "SPEC"/"DRM" strings and
    // Wbfm->NFM guess were NOT reproduced).
    REQUIRE_FALSE(ToTciString(RxMode::Spec).has_value());
    REQUIRE_FALSE(ToTciString(RxMode::Drm).has_value());
    REQUIRE_FALSE(ToTciString(RxMode::Wbfm).has_value());
}

TEST_CASE("TryFromTciString accepts both fm and nfm, mapping to the same real mode", "[tci]") {
    REQUIRE(TryFromTciString("fm") == RxMode::Fm);
    REQUIRE(TryFromTciString("nfm") == RxMode::Fm);
    REQUIRE(TryFromTciString("NFM") == RxMode::Fm); // case-insensitive
}

TEST_CASE("TryFromTciString round-trips every real mode ToTciString produces", "[tci]") {
    for (auto mode : {RxMode::Lsb, RxMode::Usb, RxMode::Dsb, RxMode::CwL, RxMode::CwU,
                       RxMode::Fm, RxMode::Am, RxMode::DigU, RxMode::DigL, RxMode::Sam}) {
        auto tciString = ToTciString(mode);
        REQUIRE(tciString.has_value());
        auto roundTripped = TryFromTciString(*tciString);
        REQUIRE(roundTripped.has_value());
        REQUIRE(*roundTripped == mode);
    }
}

TEST_CASE("TryFromTciString returns nullopt for an unrecognized string", "[tci]") {
    REQUIRE_FALSE(TryFromTciString("bogus").has_value());
}

// AgcMode <-> TCI agc_mode wire mapping, 2026-08-21 - see
// tci_mode_mapper.hpp's own remarks ("med" chosen as the canonical
// outbound synonym for Medium).
using hl2::wdsp::AgcMode;

TEST_CASE("AgcModeToTciString matches the real agc_mode set", "[tci]") {
    REQUIRE(AgcModeToTciString(AgcMode::Off) == "off");
    REQUIRE(AgcModeToTciString(AgcMode::Long) == "long");
    REQUIRE(AgcModeToTciString(AgcMode::Slow) == "slow");
    REQUIRE(AgcModeToTciString(AgcMode::Medium) == "med");
    REQUIRE(AgcModeToTciString(AgcMode::Fast) == "fast");
    REQUIRE(AgcModeToTciString(AgcMode::Custom) == "custom");
}

TEST_CASE("AgcModeFromTciString accepts both real synonyms for Off and Medium", "[tci]") {
    REQUIRE(AgcModeFromTciString("off") == AgcMode::Off);
    REQUIRE(AgcModeFromTciString("fixd") == AgcMode::Off);
    REQUIRE(AgcModeFromTciString("med") == AgcMode::Medium);
    REQUIRE(AgcModeFromTciString("normal") == AgcMode::Medium);
    REQUIRE(AgcModeFromTciString("MED") == AgcMode::Medium); // case-insensitive
}

TEST_CASE("AgcModeFromTciString round-trips every real mode AgcModeToTciString produces", "[tci]") {
    for (auto mode : {AgcMode::Off, AgcMode::Long, AgcMode::Slow, AgcMode::Medium, AgcMode::Fast, AgcMode::Custom}) {
        auto tciString = AgcModeToTciString(mode);
        REQUIRE(tciString.has_value());
        auto roundTripped = AgcModeFromTciString(*tciString);
        REQUIRE(roundTripped.has_value());
        REQUIRE(*roundTripped == mode);
    }
}

TEST_CASE("AgcModeFromTciString returns nullopt for an unrecognized string", "[tci]") {
    REQUIRE_FALSE(AgcModeFromTciString("bogus").has_value());
}
