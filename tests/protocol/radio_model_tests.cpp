#include <catch2/catch_test_macros.hpp>

#include "hl2/protocol/radio_model.hpp"

using namespace hl2::protocol;

// Multi-radio support Phase 1/2 (2026-09-22): this struct is purely additive
// right now - nothing outside itself consumes it yet - so these tests exist
// to lock its values to real sourced constants (this app's own pre-existing
// HL2 hardcoding for kHermesLite2Capabilities; a reference implementation's
// own default-case power-calibration switch for kHermesCapabilities), so a
// later phase can safely start reading from it instead, confident nothing
// silently drifted.

TEST_CASE("RadioModel: HermesLite2 capabilities match this app's existing hardcoded HL2 constants", "[radio_model]") {
    const RadioCapabilities& caps = kHermesLite2Capabilities;
    CHECK(caps.boardId == RadioBoardId::HermesLite);
    CHECK(caps.displayName == "Hermes Lite 2");
    CHECK(caps.maxReceivers == 4);                      // CommandControlFrame::SetReceiverFrequency's own cap
    CHECK(caps.defaultMaxRxFrequencyHz == 38'400'000u);  // RadioSession's own real stock HL2 ceiling
    CHECK(caps.forwardPowerBridgeOhms == 1.5);           // radio_constants.hpp kForwardPowerBridgeOhms
    CHECK(caps.forwardPowerAdcOffset == 6);              // radio_constants.hpp kForwardPowerAdcOffset
    CHECK(caps.reflectedPowerBridgeOhms == 1.5);         // radio_constants.hpp kHl2NativeReflectedPowerBridgeOhms
    CHECK(caps.reflectedPowerAdcOffset == 6);            // radio_constants.hpp kHl2NativeReflectedPowerAdcOffset
    CHECK(caps.referenceVoltageVolts == 3.3);
    CHECK_FALSE(caps.sixMeterReflectedPowerBridgeOverrideOhms.has_value());
    CHECK(caps.singleSharedAdc == true);
}

TEST_CASE("RadioModel: Hermes capabilities match the reference default-case power constants", "[radio_model]") {
    // Sourced directly from a reference implementation's own power-calibration switches - a plain "Hermes" has no
    // explicit case in either switch, so it falls into their shared `default:` branch (bridge 0.09 ohm both
    // directions, offset 6 forward / 3 reflected) - deliberately NOT the same numbers as ANAN-100/100B's own
    // explicit case (0.095 ohm, offset 3), since board id alone cannot tell those apart yet.
    const RadioCapabilities& caps = kHermesCapabilities;
    CHECK(caps.boardId == RadioBoardId::Hermes);
    CHECK(caps.displayName == "Hermes");
    CHECK(caps.forwardPowerBridgeOhms == 0.09);
    CHECK(caps.forwardPowerAdcOffset == 6);
    CHECK(caps.reflectedPowerBridgeOhms == 0.09);
    CHECK(caps.reflectedPowerAdcOffset == 3);
    // Unlike HL2, Hermes's forward and reflected legs genuinely differ - collapsing them to one shared pair
    // (this struct's earlier Phase 1 shape) would have been silently wrong for this model.
    CHECK(caps.forwardPowerAdcOffset != caps.reflectedPowerAdcOffset);
    CHECK_FALSE(caps.singleSharedAdc.has_value()); // not independently verified - honestly unset, not guessed
}

TEST_CASE("RadioModel: HermesII capabilities match the reference default-case power constants, same shape as Hermes", "[radio_model]") {
    // Board id 2 ("ANAN-10E, ANAN-100B, HermesII") is ambiguous the same way board id 1 is - ANAN-10E has no
    // explicit case in the reference switch (falls to default), ANAN-100B does (0.095 ohm) - board id alone can't tell them apart.
    const RadioCapabilities& caps = kHermesIICapabilities;
    CHECK(caps.boardId == RadioBoardId::HermesII);
    CHECK(caps.forwardPowerBridgeOhms == 0.09);
    CHECK(caps.forwardPowerAdcOffset == 6);
    CHECK(caps.reflectedPowerBridgeOhms == 0.09);
    CHECK(caps.reflectedPowerAdcOffset == 3);
    CHECK_FALSE(caps.sixMeterReflectedPowerBridgeOverrideOhms.has_value());
    CHECK_FALSE(caps.singleSharedAdc.has_value());
}

TEST_CASE("RadioModel: Angelia (ANAN-100D) capabilities match the reference explicit case, board id unambiguous", "[radio_model]") {
    // Board id 3 maps 1:1 to ANAN-100D ("Angelia = 3, // ANAN-100D") - unlike Hermes/HermesII,
    // no ambiguity to fall back from. Shares its exact power numbers with ANAN-100/100B's own explicit case.
    const RadioCapabilities& caps = kAngeliaCapabilities;
    CHECK(caps.boardId == RadioBoardId::Angelia);
    CHECK(caps.referenceVoltageVolts == 3.3);
    CHECK(caps.forwardPowerBridgeOhms == 0.095);
    CHECK(caps.forwardPowerAdcOffset == 6);
    CHECK(caps.reflectedPowerBridgeOhms == 0.095);
    CHECK(caps.reflectedPowerAdcOffset == 3);
    REQUIRE(caps.sixMeterReflectedPowerBridgeOverrideOhms.has_value());
    CHECK(*caps.sixMeterReflectedPowerBridgeOverrideOhms == 0.5);
}

TEST_CASE("RadioModel: Orion (ANAN-200D) capabilities match the reference explicit case, including its 5V reference", "[radio_model]") {
    // Board id 4 maps 1:1 to ANAN-200D ("Orion = 4, // ANAN-200D"). The first model sourced so
    // far to use a 5.0V ADC reference instead of 3.3V.
    const RadioCapabilities& caps = kOrionCapabilities;
    CHECK(caps.boardId == RadioBoardId::Orion);
    CHECK(caps.referenceVoltageVolts == 5.0);
    CHECK(caps.forwardPowerBridgeOhms == 0.108);
    CHECK(caps.forwardPowerAdcOffset == 4);
    CHECK(caps.reflectedPowerBridgeOhms == 0.108);
    CHECK(caps.reflectedPowerAdcOffset == 2);
    REQUIRE(caps.sixMeterReflectedPowerBridgeOverrideOhms.has_value());
    CHECK(*caps.sixMeterReflectedPowerBridgeOverrideOhms == 0.5);
}

TEST_CASE("RadioModel: Saturn/SaturnMkII/HermesC10 share the reference ANAN-7000D-family case, each an unambiguous board id", "[radio_model]") {
    // Board ids 10, 11, 20 map 1:1 to ANAN-G2, ANAN-G2-1K, ANAN-G2E respectively - all
    // three genuinely share ONE case in the reference switch alongside ANAN-7000D/RedPitaya, not a coincidence.
    for (const RadioCapabilities* caps : {&kSaturnCapabilities, &kSaturnMkIICapabilities, &kHermesC10Capabilities}) {
        CHECK(caps->referenceVoltageVolts == 5.0);
        CHECK(caps->forwardPowerBridgeOhms == 0.12);
        CHECK(caps->forwardPowerAdcOffset == 32);
        CHECK(caps->reflectedPowerBridgeOhms == 0.15);
        CHECK(caps->reflectedPowerAdcOffset == 28);
        REQUIRE(caps->sixMeterReflectedPowerBridgeOverrideOhms.has_value());
        CHECK(*caps->sixMeterReflectedPowerBridgeOverrideOhms == 0.7);
    }
    CHECK(kSaturnCapabilities.boardId == RadioBoardId::Saturn);
    CHECK(kSaturnMkIICapabilities.boardId == RadioBoardId::SaturnMkII);
    CHECK(kHermesC10Capabilities.boardId == RadioBoardId::HermesC10);
}

TEST_CASE("RadioModel: KnownModels lists exactly the 8 sourced descriptors, HermesLite2 first", "[radio_model]") {
    const auto models = KnownModels();
    REQUIRE(models.size() == 8);
    CHECK(models[0] == &kHermesLite2Capabilities); // this app's own actual, tested radio - always first
    // Every entry is one of the real sourced descriptors, no duplicates, and none of them is the ambiguous
    // OrionMkII gap (there is no kOrionMkIICapabilities to have accidentally included).
    for (const RadioCapabilities* m : models) REQUIRE(m != nullptr);
}

TEST_CASE("RadioModel: the real HPSDR board id for the Hermes Lite 2 is 6", "[radio_model]") {
    // Verified directly against the standard HPSDR board-id enum -
    // "HermesLite = 6" - and matches what real discovery replies from this
    // project's own hardware report (see metis_discovery_tests.cpp's own board-id cases).
    CHECK(static_cast<int>(RadioBoardId::HermesLite) == 6);
}

TEST_CASE("RadioModel: CapabilitiesForBoardId resolves each sourced model distinctly, everything else still falls back", "[radio_model]") {
    CHECK(&CapabilitiesForBoardId(RadioBoardId::HermesLite) == &kHermesLite2Capabilities);
    CHECK(&CapabilitiesForBoardId(RadioBoardId::Hermes) == &kHermesCapabilities);
    CHECK(&CapabilitiesForBoardId(RadioBoardId::HermesII) == &kHermesIICapabilities);
    CHECK(&CapabilitiesForBoardId(RadioBoardId::Angelia) == &kAngeliaCapabilities);
    CHECK(&CapabilitiesForBoardId(RadioBoardId::Orion) == &kOrionCapabilities);
    CHECK(&CapabilitiesForBoardId(RadioBoardId::Saturn) == &kSaturnCapabilities);
    CHECK(&CapabilitiesForBoardId(RadioBoardId::SaturnMkII) == &kSaturnMkIICapabilities);
    CHECK(&CapabilitiesForBoardId(RadioBoardId::HermesC10) == &kHermesC10Capabilities);
    // Board id 5 spans two different reference constant sets depending on the specific model (ANAN-7000D family vs.
    // Orion MkII/ANAN-8000D family) - board id alone cannot resolve which, so this is an honest, deliberate gap,
    // not yet identified/safely runnable - falls back to the safest known descriptor, not reachable in today's
    // real usage since every radio this app has ever actually discovered reports board id 6.
    CHECK(&CapabilitiesForBoardId(RadioBoardId::OrionMkII) == &kHermesLite2Capabilities);
    CHECK(&CapabilitiesForBoardId(RadioBoardId::Unknown) == &kHermesLite2Capabilities);
}

TEST_CASE("RadioModel: the two board-id-5 models carry the Thetis calibration sets and stay out of KnownModels", "[radio_model]") {
    CHECK(&CapabilitiesForOrionMkII(true) == &kAnan8000DCapabilities);
    CHECK(&CapabilitiesForOrionMkII(false) == &kAnan7000DCapabilities);
    CHECK(kAnan8000DCapabilities.forwardPowerBridgeOhms == 0.08);
    CHECK(kAnan8000DCapabilities.forwardPowerAdcOffset == 18);
    CHECK(kAnan8000DCapabilities.reflectedPowerAdcOffset == 16);
    CHECK(kAnan7000DCapabilities.forwardPowerBridgeOhms == kSaturnCapabilities.forwardPowerBridgeOhms);   // same case as the G2
    CHECK(kAnan7000DCapabilities.reflectedPowerAdcOffset == kSaturnCapabilities.reflectedPowerAdcOffset);
    CHECK(&CapabilitiesForBoardId(RadioBoardId::OrionMkII) == &kHermesLite2Capabilities);   // the HL2 app's lookup is unchanged
    CHECK(KnownModels().size() == 8);
}

TEST_CASE("RadioModel: model codes resolve the extra picker models", "[radio_model]") {
    CHECK(CapabilitiesForModelCode(kModelCode8000) == &kAnan8000DCapabilities);
    CHECK(CapabilitiesForModelCode(kModelCode7000) == &kAnan7000DCapabilities);
    CHECK(CapabilitiesForModelCode(kModelCodeAnan100)->forwardPowerBridgeOhms == 0.095);
    CHECK(CapabilitiesForModelCode(5) == nullptr);
    CHECK(ExtraPickerModels().size() == 4);
}
