#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "radio_constants.hpp"

using namespace hl2::gui;

// Multi-radio support, Phase 7 (2026-09-22): RawForwardPowerWatts/RawHl2NativeReflectedPowerWatts were rewired to
// read their bridge/offset/reference-voltage constants from a hl2::protocol::RadioCapabilities parameter instead of
// their own hardcoded literals, defaulting to kHermesLite2Capabilities. These tests are the regression guard: they
// compute the SAME formula independently, by hand, with the literal numbers this app always used before that
// rewiring (3.3V, 1.5 ohm, offset 6), and assert the rewired function's default-argument output still matches it
// exactly, for a spread of raw ADC counts including the real edge cases (0, at-offset, saturated).
TEST_CASE("RawForwardPowerWatts defaults to bit-identical HL2 output after the Phase 7 model-parameter rewiring", "[gui]") {
    auto expectedHl2 = [](int rawAdcCount) {
        double volts = std::max(0, rawAdcCount - 6) / 4095.0 * 3.3;
        return volts * volts / 1.5;
    };
    for (int raw : {0, 5, 6, 7, 100, 500, 2048, 4095, 4200}) {
        CHECK(RawForwardPowerWatts(raw) == Catch::Approx(expectedHl2(raw)));
        // Passing the default model explicitly must give the identical result - no hidden second code path.
        CHECK(RawForwardPowerWatts(raw, hl2::protocol::kHermesLite2Capabilities) == Catch::Approx(expectedHl2(raw)));
    }
}

TEST_CASE("RawHl2NativeReflectedPowerWatts defaults to bit-identical HL2 output after the Phase 7 rewiring", "[gui]") {
    auto expectedHl2 = [](int rawAdcCount) {
        double volts = std::max(0, rawAdcCount - 6) / 4095.0 * 3.3;
        return volts * volts / 1.5;
    };
    for (int raw : {0, 5, 6, 7, 100, 500, 2048, 4095, 4200}) {
        CHECK(RawHl2NativeReflectedPowerWatts(raw) == Catch::Approx(expectedHl2(raw)));
    }
}

TEST_CASE("RawForwardPowerWatts genuinely varies with the model parameter - not silently ignored", "[gui]") {
    // Orion has a real, distinct forward-power formula (0.108 ohm bridge, offset 4, 5.0V reference) - if the
    // rewiring accepted `model` but never actually used it, this would equal the HL2 default instead of differing.
    const int raw = 2000;
    CHECK(RawForwardPowerWatts(raw, hl2::protocol::kHermesLite2Capabilities) !=
          Catch::Approx(RawForwardPowerWatts(raw, hl2::protocol::kOrionCapabilities)));
}

TEST_CASE("RawHl2NativeReflectedPowerWatts's band6m override only applies when the model actually has one", "[gui]") {
    const int raw = 2000;
    // HL2 has no B6M override (nullopt) - band6m=true must be a no-op for it.
    CHECK(RawHl2NativeReflectedPowerWatts(raw, hl2::protocol::kHermesLite2Capabilities, /*band6m=*/true) ==
          Catch::Approx(RawHl2NativeReflectedPowerWatts(raw, hl2::protocol::kHermesLite2Capabilities, /*band6m=*/false)));
    // Orion DOES have one (0.5 ohm on 6m vs 0.108 ohm normally) - band6m=true must change the result.
    CHECK(RawHl2NativeReflectedPowerWatts(raw, hl2::protocol::kOrionCapabilities, /*band6m=*/true) !=
          Catch::Approx(RawHl2NativeReflectedPowerWatts(raw, hl2::protocol::kOrionCapabilities, /*band6m=*/false)));
}

TEST_CASE("ComputeTunePower spans the full 0-15 drive register across the whole percent range", "[gui]") {
    // No dead zone at the bottom - the old formula pinned driveLevel=0 for
    // every percent <=51.
    REQUIRE(ComputeTunePower(0).driveLevel == 0);
    REQUIRE(ComputeTunePower(25).driveLevel > 0);
    REQUIRE(ComputeTunePower(50).driveLevel > 0);
    // No dead zone at the top - the old formula pinned driveLevel=15 for
    // every percent >=62.
    REQUIRE(ComputeTunePower(100).driveLevel == 15);
    REQUIRE(ComputeTunePower(75).driveLevel < 15);
}

TEST_CASE("ComputeTunePower's driveLevel is monotonically non-decreasing with percent", "[gui]") {
    int previous = ComputeTunePower(0).driveLevel;
    for (int percent = 1; percent <= 100; percent++) {
        int current = ComputeTunePower(percent).driveLevel;
        REQUIRE(current >= previous);
        previous = current;
    }
}

TEST_CASE("ComputeTunePower's driveLevel never leaves the real 4-bit register range", "[gui]") {
    for (int percent = 0; percent <= 100; percent++) {
        int driveLevel = ComputeTunePower(percent).driveLevel;
        REQUIRE(driveLevel >= 0);
        REQUIRE(driveLevel <= 15);
    }
}

TEST_CASE("ComputeAudioTaperGain is exact silence at 0 and exact unity at 100", "[gui]") {
    REQUIRE(ComputeAudioTaperGain(0) == 0.0);
    REQUIRE(ComputeAudioTaperGain(100) == Catch::Approx(1.0).margin(1e-9));
}

TEST_CASE("ComputeAudioTaperGain is monotonically increasing with no flat region or cliff", "[gui]") {
    double previous = ComputeAudioTaperGain(0);
    for (int percent = 1; percent <= 100; percent++) {
        double current = ComputeAudioTaperGain(percent);
        REQUIRE(current > previous);
        // No single 1-percent step should ever jump by more than 10% of
        // full-scale gain - guards against reintroducing a cliff like
        // ComputeTunePower's old dead-zone/ramp/dead-zone shape.
        REQUIRE(current - previous < 0.10);
        previous = current;
    }
}

TEST_CASE("ComputeAudioTaperGain clamps out-of-range percentages", "[gui]") {
    REQUIRE(ComputeAudioTaperGain(-10) == 0.0);
    REQUIRE(ComputeAudioTaperGain(150) == Catch::Approx(1.0).margin(1e-9));
}

TEST_CASE("ComputeN2adrLpfBit maps every ham band to its N2ADR LPF stage", "[gui]") {
    // {frequency Hz, expected LPF bit} - one mid-band and both edges per band.
    struct Case { uint32_t hz; int bit; };
    const Case cases[] = {
        {1'800'000, 0}, {1'900'000, 0}, {1'999'999, 0},           // 160m
        {3'500'000, 1}, {3'750'000, 1}, {3'999'999, 1},           // 80m
        {5'357'000, 2}, {7'000'000, 2}, {7'299'999, 2},           // 60/40m
        {10'136'000, 3}, {14'000'000, 3}, {14'349'999, 3},        // 30/20m
        {18'100'000, 4}, {21'000'000, 4}, {21'449'999, 4},        // 17/15m
        {24'890'000, 5}, {24'950'000, 5},                         // 12m
        {25'615'000, 5}, {27'185'000, 5}, {27'999'999, 5},        // 11m CB shares the 12/10m LPF
        {28'000'000, 5}, {28'400'000, 5}, {29'699'999, 5},        // 10m
    };
    for (const auto& c : cases) {
        INFO("freq Hz = " << c.hz);
        REQUIRE(ComputeN2adrLpfBit(c.hz) == c.bit);
    }
}

TEST_CASE("ComputeN2adrLpfBit bypasses (-1) outside the board's covered range", "[gui]") {
    REQUIRE(ComputeN2adrLpfBit(1'000'000) == -1);
    REQUIRE(ComputeN2adrLpfBit(50'100'000) == -1); // 6m - no LPF stage
}

TEST_CASE("Every default band frequency in kBands selects a real N2ADR LPF stage", "[gui]") {
    for (const auto& band : kBands) {
        INFO("band " << band.Name.toStdString());
        REQUIRE(ComputeN2adrLpfBit(static_cast<uint32_t>(band.DefaultHz)) >= 0);
    }
}

// Expected values are a known-good reference implementation's own N2ADR preset,
// confirmed against the user's live database: pin 7 (bit 6) on for RX from
// 120m up, off on 160m, off on every TX row; LPF bits identical for RX and TX.
TEST_CASE("ComputeN2adrGpioValue matches the reference on receive: HPF in line from 120m up, never on 160m", "[gui]") {
    REQUIRE(ComputeN2adrGpioValue(1'900'000, false, true) == 0x01);   // 160m: LPF bit 0 only, HPF out
    REQUIRE(ComputeN2adrGpioValue(3'750'000, false, true) == 0x42);   // 80m
    REQUIRE(ComputeN2adrGpioValue(7'200'000, false, true) == 0x44);   // 40m
    REQUIRE(ComputeN2adrGpioValue(14'250'000, false, true) == 0x48);  // 20m
    REQUIRE(ComputeN2adrGpioValue(21'300'000, false, true) == 0x50);  // 15m
    REQUIRE(ComputeN2adrGpioValue(28'400'000, false, true) == 0x60);  // 10m
    REQUIRE(ComputeN2adrGpioValue(27'185'000, false, true) == 0x60);  // 11m CB uses the 10m LPF
    REQUIRE(ComputeN2adrGpioValue(2'400'000, false, true) == 0x40);   // 120m: pin 7 only (reference chkOCrcv1207)
}

TEST_CASE("ComputeN2adrGpioValue drops the Rx HPF (bit 6) while transmitting", "[gui]") {
    REQUIRE(ComputeN2adrGpioValue(7'200'000, true, true) == 0x04);    // reference xmit row: LPF only
    REQUIRE(ComputeN2adrGpioValue(28'400'000, true, true) == 0x20);
    REQUIRE(ComputeN2adrGpioValue(1'900'000, true, true) == 0x01);
}

TEST_CASE("ComputeN2adrGpioValue keeps bit 6 clear when the Rx HPF is switched off", "[gui]") {
    REQUIRE(ComputeN2adrGpioValue(7'200'000, false, false) == 0x04);
    REQUIRE(ComputeN2adrGpioValue(14'250'000, false, false) == 0x08);
}

// A known-good reference implementation's own N2ADR preset (user's live DB agrees), as
// 1-based OC pins -> bitmask. kBands order: 160,80,60,40,30,20,17,15,12,11m CB,10.
TEST_CASE("StandardOcMask HF rows match the reference N2ADR preset, with 11m CB identical to 10m", "[gui]") {
    const uint8_t rx[] = {0x01, 0x42, 0x44, 0x44, 0x48, 0x48, 0x50, 0x50, 0x60, 0x60, 0x60};
    const uint8_t tx[] = {0x01, 0x02, 0x04, 0x04, 0x08, 0x08, 0x10, 0x10, 0x20, 0x20, 0x20};
    for (size_t i = 0; i < kBands.size(); i++) {
        INFO("band " << kBands[i].Name.toStdString());
        REQUIRE(StandardOcMask(true, i, false) == rx[i]);
        REQUIRE(StandardOcMask(true, i, true) == tx[i]);
    }
    // Explicit: the CB row (index 9) is exactly the 10m row (index 10).
    REQUIRE(StandardOcMask(true, 9, false) == StandardOcMask(true, 10, false));
    REQUIRE(StandardOcMask(true, 9, true) == StandardOcMask(true, 10, true));
}

TEST_CASE("StandardOcMask SWL rows carry only pin 7 on receive (not L/MW), nothing on transmit", "[gui]") {
    REQUIRE(StandardOcMask(false, 0, false) == 0x00); // L/MW: below the HPF threshold
    for (size_t i = 1; i < kSwlBands.size(); i++) {
        INFO("swl band " << kSwlBands[i].Name.toStdString());
        REQUIRE(StandardOcMask(false, i, false) == 0x40);
        REQUIRE(StandardOcMask(false, i, true) == 0x00);
    }
    REQUIRE(StandardOcMask(true, 99, false) == 0x00); // out of range is safe
}

// DX/map spot click and DX Cluster Auto-tune (2026-09-25, user: "when im selecting some frequencies the app is
// changing the mode from LSB or USB to DIGU or DIGL"). A spot must never pull the operator out of a voice sideband
// into a digital mode; everything else behaves as it always did.
TEST_CASE("RxModeForSpot never switches USB/LSB into a digital mode", "[gui]") {
    using hl2::wdsp::RxMode;
    for (RxMode voice : {RxMode::Usb, RxMode::Lsb}) {
        for (const char* digital : {"FT8", "FT4", "RTTY", "PSK", "WSPR", "JT65", "JT9", "DIGI", "ft8", " FT8 ", "SOMETHING_ELSE"}) {
            INFO("current voice mode " << static_cast<int>(voice) << ", spot mode " << digital);
            REQUIRE(RxModeForSpot(QString(digital), voice) == voice);
        }
    }
}

TEST_CASE("RxModeForSpot keeps the current mode when the spot has no mode text", "[gui]") {
    using hl2::wdsp::RxMode;
    for (RxMode current : {RxMode::Usb, RxMode::Lsb, RxMode::Am, RxMode::Fm, RxMode::CwU, RxMode::DigU, RxMode::DigL}) {
        REQUIRE(RxModeForSpot(QString(), current) == current);
        REQUIRE(RxModeForSpot(QString("  "), current) == current);
    }
}

TEST_CASE("RxModeForSpot still follows a spot's explicit voice, CW, AM and FM modes", "[gui]") {
    using hl2::wdsp::RxMode;
    REQUIRE(RxModeForSpot("USB", RxMode::Lsb) == RxMode::Usb);
    REQUIRE(RxModeForSpot("lsb", RxMode::Usb) == RxMode::Lsb);
    REQUIRE(RxModeForSpot("CW", RxMode::Usb) == RxMode::CwU);
    REQUIRE(RxModeForSpot("AM", RxMode::Usb) == RxMode::Am);
    REQUIRE(RxModeForSpot("FM", RxMode::Lsb) == RxMode::Fm);
}

TEST_CASE("RxModeForSpot still selects DIGU for a digital spot when not on a voice sideband", "[gui]") {
    using hl2::wdsp::RxMode;
    // Already-digital or non-voice modes keep the earlier behaviour: an FT8 spot goes to DIGU (a deliberate switch
    // from CW/AM/FM/digital, not an unwanted knock out of USB/LSB).
    for (RxMode current : {RxMode::CwU, RxMode::Am, RxMode::Fm, RxMode::DigL, RxMode::DigU}) {
        REQUIRE(RxModeForSpot("FT8", current) == RxMode::DigU);
    }
}

// TUNE tone magnitude, rewritten 2026-09-25 as this project's own maths (user: use our own maths rather than another
// application's formula). It rises linearly from 0.4 at 0 percent to exactly 1.0 (digital full scale) at 100 percent,
// never exceeds 1.0, and - the safety guard - is never larger than the previous (percent + 40) / 100 formula at any
// slider position, so the rewrite cannot make any setting transmit more RF than before.
TEST_CASE("ComputeTunePower's tone magnitude runs from 0.4 to exactly full scale", "[gui]") {
    REQUIRE(ComputeTunePower(0).toneMagnitude == Catch::Approx(kTuneToneMinMagnitude).margin(1e-12));
    REQUIRE(ComputeTunePower(100).toneMagnitude == Catch::Approx(kTuneToneMaxMagnitude).margin(1e-12));
    REQUIRE(ComputeTunePower(50).toneMagnitude == Catch::Approx(0.7).margin(1e-12)); // linear midpoint
}

TEST_CASE("ComputeTunePower's tone magnitude never exceeds digital full scale", "[gui]") {
    for (int percent = -20; percent <= 250; percent++) { // includes out-of-range input, which is clamped
        INFO("percent " << percent);
        REQUIRE(ComputeTunePower(percent).toneMagnitude <= 1.0);
        REQUIRE(ComputeTunePower(percent).toneMagnitude >= kTuneToneMinMagnitude);
    }
}

TEST_CASE("ComputeTunePower's tone magnitude rises with the slider", "[gui]") {
    double previous = ComputeTunePower(0).toneMagnitude;
    for (int percent = 1; percent <= 100; percent++) {
        double current = ComputeTunePower(percent).toneMagnitude;
        REQUIRE(current > previous);
        previous = current;
    }
}

TEST_CASE("ComputeTunePower's tone magnitude is never larger than the previous formula's", "[gui]") {
    for (int percent = 0; percent <= 100; percent++) {
        INFO("percent " << percent);
        const double previousFormula = (percent + 40) / 100.0; // what this function returned before 2026-09-25
        REQUIRE(ComputeTunePower(percent).toneMagnitude <= previousFormula + 1e-12);
    }
}

TEST_CASE("ComputeTunePower clamps out-of-range percent for the drive register too", "[gui]") {
    REQUIRE(ComputeTunePower(-5).driveLevel == 0);
    REQUIRE(ComputeTunePower(250).driveLevel == 15);
}

// "+MNF" notch placement (NewNotchFrequencyHz), 2026-09-25 - this project's own rules: land the notch on the audio the
// operator hears, keep CW on the pitch, avoid sitting on an AM carrier, and never stack two notches on one spot.
TEST_CASE("NewNotchFrequencyHz puts an SSB notch in the middle of the passband", "[gui]") {
    using hl2::wdsp::RxMode;
    // USB 2400 Hz: edges are 50..2450 Hz above the VFO, centre 1250 Hz.
    auto usb = NewNotchFrequencyHz(7'100'000.0, RxMode::Usb, 2400.0, 200.0, {});
    REQUIRE(usb.has_value());
    REQUIRE(*usb == Catch::Approx(7'100'000.0 + 1250.0));
    // LSB is the mirror image, below the VFO.
    auto lsb = NewNotchFrequencyHz(7'100'000.0, RxMode::Lsb, 2400.0, 200.0, {});
    REQUIRE(lsb.has_value());
    REQUIRE(*lsb == Catch::Approx(7'100'000.0 - 1250.0));
}

TEST_CASE("NewNotchFrequencyHz keeps CW on the VFO and offsets a symmetric AM passband by a quarter width", "[gui]") {
    using hl2::wdsp::RxMode;
    auto cw = NewNotchFrequencyHz(14'050'000.0, RxMode::CwU, 400.0, 200.0, {});
    REQUIRE(cw.has_value());
    REQUIRE(*cw == Catch::Approx(14'050'000.0));
    // AM 8000 Hz: the passband centre is the carrier, so it goes a quarter width (2000 Hz) above it instead.
    auto am = NewNotchFrequencyHz(9'000'000.0, RxMode::Am, 8000.0, 200.0, {});
    REQUIRE(am.has_value());
    REQUIRE(*am == Catch::Approx(9'000'000.0 + 2000.0));
}

TEST_CASE("NewNotchFrequencyHz rounds to a whole Hz", "[gui]") {
    using hl2::wdsp::RxMode;
    auto result = NewNotchFrequencyHz(7'100'000.4, RxMode::CwU, 400.0, 200.0, {});
    REQUIRE(result.has_value());
    REQUIRE(*result == Catch::Approx(7'100'000.0));
}

TEST_CASE("NewNotchFrequencyHz steps to a free spot when the first choice is taken", "[gui]") {
    using hl2::wdsp::RxMode;
    const double first = 14'050'000.0;
    // First choice occupied (within 10 Hz counts as occupied): take one width above.
    auto second = NewNotchFrequencyHz(first, RxMode::CwU, 400.0, 200.0, {first + 4.0});
    REQUIRE(second.has_value());
    REQUIRE(*second == Catch::Approx(first + 200.0));
    // First and the one above occupied: take one width below.
    auto third = NewNotchFrequencyHz(first, RxMode::CwU, 400.0, 200.0, {first, first + 200.0});
    REQUIRE(third.has_value());
    REQUIRE(*third == Catch::Approx(first - 200.0));
    // Then two widths above, and so on outward.
    auto fourth = NewNotchFrequencyHz(first, RxMode::CwU, 400.0, 200.0, {first, first + 200.0, first - 200.0});
    REQUIRE(fourth.has_value());
    REQUIRE(*fourth == Catch::Approx(first + 400.0));
}

TEST_CASE("NewNotchFrequencyHz never returns a non-positive frequency", "[gui]") {
    using hl2::wdsp::RxMode;
    // Tuned right at the bottom edge: candidates at or below 0 Hz are skipped.
    auto result = NewNotchFrequencyHz(100.0, RxMode::CwU, 400.0, 200.0, {100.0});
    REQUIRE(result.has_value());
    REQUIRE(*result > 0.0);
}

// Home-location setting: Maidenhead locator -> centre-of-square latitude/longitude.
TEST_CASE("MaidenheadToLatLon decodes 4, 6 and 8 character locators to the square's centre", "[gui]") {
    // JJ00 is the square just north-east of the equator/prime meridian crossing: lon 0..2, lat 0..1.
    auto four = MaidenheadToLatLon("JJ00");
    REQUIRE(four.has_value());
    REQUIRE(four->first == Catch::Approx(0.5));
    REQUIRE(four->second == Catch::Approx(1.0));

    // Case-insensitive, surrounding spaces ignored. IO91wm is the classic central-England example.
    auto six = MaidenheadToLatLon("  io91WM ");
    REQUIRE(six.has_value());
    REQUIRE(six->first == Catch::Approx(51.5208).margin(0.001));
    REQUIRE(six->second == Catch::Approx(-0.125).margin(0.001));

    // Extended square narrows it further: stays inside the 6-character cell.
    auto eight = MaidenheadToLatLon("IO91wm55");
    REQUIRE(eight.has_value());
    REQUIRE(std::abs(eight->first - six->first) < 1.0 / 24.0);
    REQUIRE(std::abs(eight->second - six->second) < 2.0 / 24.0);
}

TEST_CASE("MaidenheadToLatLon rejects malformed locators", "[gui]") {
    REQUIRE_FALSE(MaidenheadToLatLon("").has_value());
    REQUIRE_FALSE(MaidenheadToLatLon("IO9").has_value());       // wrong length
    REQUIRE_FALSE(MaidenheadToLatLon("IO91w").has_value());     // wrong length
    REQUIRE_FALSE(MaidenheadToLatLon("SO91").has_value());      // field letter past R
    REQUIRE_FALSE(MaidenheadToLatLon("IOAB").has_value());      // digits expected
    REQUIRE_FALSE(MaidenheadToLatLon("IO91yz").has_value());    // subsquare letter past X
    REQUIRE_FALSE(MaidenheadToLatLon("IO91wm5x").has_value());  // extended square must be digits
}

// ComputeTxFilterEdges - previously untested. AM's own width became
// selectable 2026-09-27 (user: "include bandwith choices for 4k, 5k 8k,
// 10k for ssb and am") - it used to silently ignore ssbWidthHz entirely
// and always return the fixed kAmFmHalfWidthHz constant. FM deliberately
// keeps that old fixed behavior (real bandwidth is deviation-based, not
// an operator-adjustable audio passband the same way AM/SSB are).
TEST_CASE("ComputeTxFilterEdges makes AM's own width selectable, symmetric around center", "[gui]") {
    auto [low, high] = ComputeTxFilterEdges(hl2::wdsp::TxMode::Am, 8000.0);
    REQUIRE(low == Catch::Approx(-4000.0));
    REQUIRE(high == Catch::Approx(4000.0));

    auto [low2, high2] = ComputeTxFilterEdges(hl2::wdsp::TxMode::Am, 10000.0);
    REQUIRE(low2 == Catch::Approx(-5000.0));
    REQUIRE(high2 == Catch::Approx(5000.0));
}

TEST_CASE("ComputeTxFilterEdges leaves FM's width fixed regardless of the combo's own value", "[gui]") {
    auto [lowNarrow, highNarrow] = ComputeTxFilterEdges(hl2::wdsp::TxMode::Fm, 3000.0);
    auto [lowWide, highWide] = ComputeTxFilterEdges(hl2::wdsp::TxMode::Fm, 10000.0);
    REQUIRE(lowNarrow == Catch::Approx(lowWide));
    REQUIRE(highNarrow == Catch::Approx(highWide));
}

TEST_CASE("ComputeTxFilterEdges keeps USB/LSB's own offset-from-carrier shape, not AM's symmetric one", "[gui]") {
    // USB/LSB edges sit entirely on ONE side of center (an offset, not a
    // symmetric span) - confirms AM's new symmetric formula didn't leak
    // into the SSB cases by accident.
    auto [lowUsb, highUsb] = ComputeTxFilterEdges(hl2::wdsp::TxMode::Usb, 3980.0);
    REQUIRE(lowUsb > 0.0);
    REQUIRE(highUsb > lowUsb);

    auto [lowLsb, highLsb] = ComputeTxFilterEdges(hl2::wdsp::TxMode::Lsb, 3980.0);
    REQUIRE(lowLsb < 0.0);
    REQUIRE(highLsb < 0.0);
}

TEST_CASE("BandPlanSegmentsForRegion still shows mode segments for Extended (No Limits), not a blank ruler", "[gui]") {
    // "No Limits" means nothing restricts the operator - it was never meant
    // to mean the ruler shows nothing at all. Extended reuses Region 1's
    // own segments (the best-sourced of the three) as that reference.
    const auto& extended = BandPlanSegmentsForRegion(BandPlanRegion::Extended);
    const auto& iaru1 = BandPlanSegmentsForRegion(BandPlanRegion::Iaru1);
    REQUIRE_FALSE(extended.empty());
    REQUIRE(&extended == &iaru1);
}

TEST_CASE("60m defaults to USB while the other bands below 10 MHz stay LSB", "[gui][bands]") {
    CHECK_FALSE(hl2::gui::IsLsbVoiceFrequency(5'357'000));   // 60m
    CHECK_FALSE(hl2::gui::IsLsbVoiceFrequency(5'100'000));
    CHECK(hl2::gui::IsLsbVoiceFrequency(3'700'000));         // 80m
    CHECK(hl2::gui::IsLsbVoiceFrequency(7'100'000));         // 40m
    CHECK_FALSE(hl2::gui::IsLsbVoiceFrequency(14'200'000));  // 20m
}

TEST_CASE("Digital modes need the upper sideband", "[gui][digitalmode]") {
    using hl2::wdsp::RxMode;
    using hl2::wdsp::TxMode;
    CHECK(IsUpperSidebandForDigital(RxMode::Usb));
    CHECK(IsUpperSidebandForDigital(RxMode::DigU));
    CHECK_FALSE(IsUpperSidebandForDigital(RxMode::Lsb));
    CHECK_FALSE(IsUpperSidebandForDigital(RxMode::DigL));
    CHECK(IsUpperSidebandForDigital(TxMode::Usb));
    CHECK(IsUpperSidebandForDigital(TxMode::DigU));
    CHECK_FALSE(IsUpperSidebandForDigital(TxMode::Lsb));
    CHECK_FALSE(IsUpperSidebandForDigital(TxMode::DigL));
    CHECK_FALSE(IsUpperSidebandForDigital(TxMode::Am));
    CHECK_FALSE(IsUpperSidebandForDigital(TxMode::Fm));
}

TEST_CASE("The mode given back after digital decoding suits the band the receiver is on by then", "[gui][digitalmode]") {
    using hl2::wdsp::RxMode;
    CHECK(RxModeToRestore(RxMode::Usb, 14074000, 7074000) == RxMode::Lsb);    // 20 m to 40 m
    CHECK(RxModeToRestore(RxMode::Lsb, 7100000, 14200000) == RxMode::Usb);    // 40 m to 20 m
    CHECK(RxModeToRestore(RxMode::Usb, 14074000, 21074000) == RxMode::Usb);
    CHECK(RxModeToRestore(RxMode::Lsb, 3700000, 7100000) == RxMode::Lsb);
    CHECK(RxModeToRestore(RxMode::Lsb, 3700000, 5357000) == RxMode::Usb);     // 60 m is upper sideband
    CHECK(RxModeToRestore(RxMode::Usb, 7100000, 7150000) == RxMode::Usb);     // an unusual choice on the same side is kept
    CHECK(RxModeToRestore(RxMode::Am, 14074000, 7074000) == RxMode::Am);      // only USB and LSB follow the band
    CHECK(RxModeToRestore(RxMode::DigL, 14074000, 7074000) == RxMode::DigL);
    CHECK(RxModeToRestore(RxMode::Usb, 0, 7074000) == RxMode::Usb);           // not known: as it was
    CHECK(RxModeToRestore(RxMode::Usb, 14074000, 0) == RxMode::Usb);
}

TEST_CASE("FT8 and WSPR on RX2 transmit there only when nothing else sets the transmit frequency", "[digitalmode]") {
    using hl2::wdsp::RxMode;
    using hl2::gui::DigitalRx2TxBlocker;
    CHECK(DigitalRx2TxBlocker(true, false, false, 14074000u, true, RxMode::DigU) == nullptr);
    CHECK(DigitalRx2TxBlocker(true, false, false, 14074000u, true, RxMode::Usb) == nullptr);
    CHECK(DigitalRx2TxBlocker(false, false, false, 14074000u, true, RxMode::DigU) != nullptr);   // RX2 off
    CHECK(DigitalRx2TxBlocker(true, true, false, 14074000u, true, RxMode::DigU) != nullptr);     // Split on
    CHECK(DigitalRx2TxBlocker(true, false, true, 14074000u, true, RxMode::DigU) != nullptr);     // RIT on
    CHECK(DigitalRx2TxBlocker(true, false, false, 0u, false, RxMode::DigU) != nullptr);          // no frequency
    CHECK(DigitalRx2TxBlocker(true, false, false, 9500000u, false, RxMode::DigU) != nullptr);    // outside the amateur bands
    CHECK(DigitalRx2TxBlocker(true, false, false, 7074000u, true, RxMode::DigL) != nullptr);     // would come out mirrored
    CHECK(DigitalRx2TxBlocker(true, false, false, 7074000u, true, RxMode::Lsb) != nullptr);
}

TEST_CASE("FM transmit deviation is the chosen figure, never wider than 5 kHz", "[radio_constants][fm]") {
    CHECK(TxFmDeviationHz(2500.0) == 2500.0);
    CHECK(TxFmDeviationHz(5000.0) == 5000.0);
    CHECK(TxFmDeviationHz(15000.0) == 5000.0);
    CHECK(TxFmDeviationHz(0.0) == 1000.0);
}

TEST_CASE("FM transmit audio: the range in force, never wider than 3000 Hz", "[gui][fm]") {
    CHECK(hl2::gui::FmTxAudioHighHz(3000.0, std::nullopt) == 3000.0);
    CHECK(hl2::gui::FmTxAudioHighHz(8000.0, std::nullopt) == 3000.0);
    CHECK(hl2::gui::FmTxAudioHighHz(2500.0, 6000.0) == 2500.0);
    CHECK(hl2::gui::FmTxAudioHighHz(3000.0, 4000.0) == 2000.0);
    CHECK(hl2::gui::FmTxAudioHighHz(3000.0, 16000.0) == 3000.0);
    const auto plain = hl2::gui::FmTxAudioPassband(300.0, 3000.0, std::nullopt, false, 500.0, 2000.0);
    CHECK(plain.first == 300.0);
    CHECK(plain.second == 3000.0);
    const auto lifted = hl2::gui::FmTxAudioPassband(300.0, 3000.0, std::nullopt, true, 500.0, 2000.0);
    CHECK(lifted.first == 500.0);
    CHECK(lifted.second == 2000.0);
    const auto crossed = hl2::gui::FmTxAudioPassband(900.0, 1000.0, std::nullopt, true, 100.0, 800.0);
    CHECK(crossed.second >= crossed.first);
}

TEST_CASE("DSB transmits both sides of the carrier, as AM does", "[gui][dsb]") {
    const auto edges = hl2::gui::ComputeTxFilterEdges(hl2::wdsp::TxMode::Dsb, 6000.0);
    CHECK(edges.first == -3000.0);
    CHECK(edges.second == 3000.0);
}
