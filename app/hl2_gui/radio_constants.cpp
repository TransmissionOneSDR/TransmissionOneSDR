#include "radio_constants.hpp"

#include <algorithm>
#include <cmath>

namespace hl2::gui {

std::pair<double, double> ComputeTxFilterEdges(hl2::wdsp::TxMode mode, double ssbWidthHz) {
    switch (mode) {
    case hl2::wdsp::TxMode::Lsb:
        return {-(kTxSsbLowEdgeOffsetHz + ssbWidthHz), -kTxSsbLowEdgeOffsetHz};
    case hl2::wdsp::TxMode::CwL:
        return {-(kTxLowEdgeOffsetHz + kTxCwWidthHz), -kTxLowEdgeOffsetHz};
    case hl2::wdsp::TxMode::CwU:
        return {kTxLowEdgeOffsetHz, kTxLowEdgeOffsetHz + kTxCwWidthHz};
    case hl2::wdsp::TxMode::DigL:
        return {-(kTxLowEdgeOffsetHz + kTxDigitalWidthHz), -kTxLowEdgeOffsetHz};
    case hl2::wdsp::TxMode::DigU:
        return {kTxLowEdgeOffsetHz, kTxLowEdgeOffsetHz + kTxDigitalWidthHz};
    case hl2::wdsp::TxMode::Dsb:   // double sideband: both sides of the carrier, the width shared between them, as AM
    case hl2::wdsp::TxMode::Am:
        // Made width-selectable 2026-09-27 (user: "include bandwith
        // choices for 4k, 5k 8k, 10k for ssb and am") - previously AM
        // silently ignored ssbWidthHz entirely and always used the fixed
        // kAmFmHalfWidthHz constant below (same one FM still uses -
        // deliberately NOT changed here, FM's real bandwidth is deviation-
        // based, not operator-adjustable the same way an SSB/AM audio
        // passband is). AM's passband is symmetric around center (unlike
        // SSB's offset-from-carrier edges), so the combo's own Hz value is
        // the FULL width split evenly either side, matching how the FM CB
        // override just below (main_window.cpp's own OnTxModeChanged)
        // already computes a symmetric override the same way.
        return {-ssbWidthHz / 2.0, ssbWidthHz / 2.0};
    case hl2::wdsp::TxMode::Fm:
        return {-kAmFmHalfWidthHz, kAmFmHalfWidthHz};
    default: // Usb
        return {kTxSsbLowEdgeOffsetHz, kTxSsbLowEdgeOffsetHz + ssbWidthHz};
    }
}

double FmTxAudioHighHz(double afHighHz, std::optional<double> cbBandwidthHz) {
    double high = std::min(afHighHz, kAmFmHalfWidthHz);
    if (cbBandwidthHz) high = std::min(high, *cbBandwidthHz / 2.0);
    return high;
}

std::pair<double, double> FmTxAudioPassband(double afLowHz, double afHighHz, std::optional<double> cbBandwidthHz, bool preEmphasis,
                                            double preLowHz, double preHighHz) {
    double low = afLowHz, high = FmTxAudioHighHz(afHighHz, cbBandwidthHz);
    if (preEmphasis) {
        low = std::max(low, preLowHz);
        high = std::min(high, preHighHz);
    }
    return {low, std::max(low, high)};
}

bool IsSsbMode(hl2::wdsp::TxMode mode) { return mode == hl2::wdsp::TxMode::Usb || mode == hl2::wdsp::TxMode::Lsb; }

bool IsUpperSidebandForDigital(hl2::wdsp::RxMode mode) { return mode == hl2::wdsp::RxMode::Usb || mode == hl2::wdsp::RxMode::DigU; }
bool IsUpperSidebandForDigital(hl2::wdsp::TxMode mode) { return mode == hl2::wdsp::TxMode::Usb || mode == hl2::wdsp::TxMode::DigU; }

const char* DigitalRx2TxBlocker(bool rx2Running, bool splitOn, bool ritOn, uint32_t rx2Hz, bool rx2InHamBand, hl2::wdsp::RxMode rx2Mode) {
    if (!rx2Running) return "RX2 is switched off";
    if (splitOn) return "switch Split off first (transmit goes on RX2's frequency)";
    if (ritOn) return "switch RIT off first (transmit goes on RX2's frequency)";
    if (rx2Hz == 0 || !rx2InHamBand) return "RX2 is not on an amateur band";
    if (!IsUpperSidebandForDigital(rx2Mode)) return "set RX2 to USB or DIGU first";
    return nullptr;
}

hl2::wdsp::RxMode RxModeToRestore(hl2::wdsp::RxMode saved, uint32_t savedHz, uint32_t nowHz) {
    using hl2::wdsp::RxMode;
    if ((saved != RxMode::Usb && saved != RxMode::Lsb) || savedHz == 0 || nowHz == 0) return saved;
    if (IsLsbVoiceFrequency(savedHz) == IsLsbVoiceFrequency(nowHz)) return saved;   // same side: keep what the operator had
    return IsLsbVoiceFrequency(nowHz) ? RxMode::Lsb : RxMode::Usb;
}

bool IsDigitalRxMode(hl2::wdsp::RxMode mode) { return mode == hl2::wdsp::RxMode::DigU || mode == hl2::wdsp::RxMode::DigL; }

hl2::wdsp::RxMode RxModeForSpot(const QString& spotMode, hl2::wdsp::RxMode currentMode) {
    using hl2::wdsp::RxMode;
    const QString m = spotMode.trimmed().toUpper();
    if (m.isEmpty()) return currentMode; // no mode information at all - never guess

    RxMode mapped = RxMode::DigU; // digital labels (FT8/FT4/RTTY/PSK/WSPR/...) have no dedicated RxMode
    if (m == "USB") mapped = RxMode::Usb;
    else if (m == "LSB") mapped = RxMode::Lsb;
    else if (m == "AM") mapped = RxMode::Am;
    else if (m == "FM") mapped = RxMode::Fm;
    else if (m == "CW") mapped = RxMode::CwU;

    // A spot must not knock the operator out of a voice sideband into a digital mode.
    if (IsDigitalRxMode(mapped) && (currentMode == RxMode::Usb || currentMode == RxMode::Lsb)) return currentMode;
    return mapped;
}

bool IsDigitalTxMode(hl2::wdsp::TxMode mode) { return mode == hl2::wdsp::TxMode::DigU || mode == hl2::wdsp::TxMode::DigL; }

DspBufferCategory GetDspCategory(hl2::wdsp::RxMode mode) {
    switch (mode) {
    case hl2::wdsp::RxMode::Fm:
        return DspBufferCategory::Fm;
    case hl2::wdsp::RxMode::CwL:
    case hl2::wdsp::RxMode::CwU:
        return DspBufferCategory::Cw;
    case hl2::wdsp::RxMode::DigU:
    case hl2::wdsp::RxMode::DigL:
    case hl2::wdsp::RxMode::Drm:
        return DspBufferCategory::Digital;
    default: // Lsb/Usb/Dsb/Am/Sam/Spec/Wbfm - falls into the Phone category
        return DspBufferCategory::Phone;
    }
}

DspBufferCategory GetDspCategory(hl2::wdsp::TxMode mode) {
    switch (mode) {
    case hl2::wdsp::TxMode::Fm:
        return DspBufferCategory::Fm;
    case hl2::wdsp::TxMode::CwL:
    case hl2::wdsp::TxMode::CwU:
        return DspBufferCategory::Cw;
    case hl2::wdsp::TxMode::DigU:
    case hl2::wdsp::TxMode::DigL:
    case hl2::wdsp::TxMode::Drm:
        return DspBufferCategory::Digital;
    default: // Lsb/Usb/Dsb/Am/Sam/Spec/AmLsb/AmUsb - falls into the Phone category
        return DspBufferCategory::Phone;
    }
}

std::pair<double, double> ComputeRxFilterEdges(hl2::wdsp::RxMode mode, double widthHz) {
    // Sign convention confirmed directly from WDSP's own RXA.c
    // (create_rxa; originally checked against 2.00): nbp0 and bp1 are both constructed with the IDENTICAL
    // default edges (-4150.0/-150.0 Hz) - matching LSB, the mode a fresh
    // channel always starts in. So negative = below center = LSB,
    // positive = above center = USB - real WDSP's own native convention,
    // not assumed (see RxChannel::SetFilterBandwidth's own remarks for
    // the fuller story, including a real bug this corrected 2026-08-16).
    constexpr double kRxCwOffsetHz = kRxCwPitchHz;
    // Low-edge constant, 2026-08-23 - briefly changed to 36.0 (a comparable
    // transceiver's own real low-edge value) as a cosmetic match, then
    // REVERTED back to 50.0 the same day when the RX1 crackling/S9+50 regression
    // reappeared immediately after - the only RX-affecting code change
    // between "confirmed resolved" and "problem is back", so reverted
    // first as the safe move rather than chasing two problems at once.
    // NOT confirmed as the actual cause yet - see
    // a project note for
    // the live status; re-attempt the 36.0 correction separately, in
    // isolation, once the regression's real cause is confirmed one way
    // or the other.
    constexpr double kRxLowEdgeHz = 50.0;
    switch (mode) {
    case hl2::wdsp::RxMode::Usb:
    case hl2::wdsp::RxMode::DigU:
        return {kRxLowEdgeHz, kRxLowEdgeHz + widthHz};
    case hl2::wdsp::RxMode::Lsb:
    case hl2::wdsp::RxMode::DigL:
        return {-(kRxLowEdgeHz + widthHz), -kRxLowEdgeHz};
    case hl2::wdsp::RxMode::CwU:
        return {kRxCwOffsetHz - widthHz / 2.0, kRxCwOffsetHz + widthHz / 2.0};
    case hl2::wdsp::RxMode::CwL:
        return {-kRxCwOffsetHz - widthHz / 2.0, -kRxCwOffsetHz + widthHz / 2.0};
    default: // AM/FM/SAM/DSB/etc - symmetric around center
        return {-widthHz / 2.0, widthHz / 2.0};
    }
}

std::optional<double> NewNotchFrequencyHz(double vfoHz, hl2::wdsp::RxMode mode, double filterWidthHz,
                                          double notchWidthHz, const std::vector<double>& existingHz) {
    using hl2::wdsp::RxMode;
    constexpr double kSameNotchToleranceHz = 10.0;
    constexpr int kMaxCandidates = 200;

    // Offset of the audible part of the signal from the tuned frequency.
    double centreOffsetHz = 0.0;
    if (mode != RxMode::CwU && mode != RxMode::CwL) {
        const auto [low, high] = ComputeRxFilterEdges(mode, filterWidthHz);
        centreOffsetHz = (low + high) / 2.0;
        if (centreOffsetHz == 0.0) centreOffsetHz = high / 2.0; // symmetric passband: avoid sitting on the carrier
    }
    const double firstChoiceHz = std::round(vfoHz + centreOffsetHz);

    auto occupied = [&existingHz](double freqHz) {
        return std::any_of(existingHz.begin(), existingHz.end(),
                           [freqHz](double f) { return std::abs(f - freqHz) <= kSameNotchToleranceHz; });
    };

    // Candidates in order: the first choice, then +1, -1, +2, -2, ... notch widths away from it.
    for (int n = 0; n < kMaxCandidates; n++) {
        const int widths = (n + 1) / 2;
        const double directionSign = (n % 2 == 1) ? 1.0 : -1.0; // odd n: above; even n > 0: below (n == 0 has 0 widths)
        const double candidateHz = firstChoiceHz + directionSign * widths * notchWidthHz;
        if (candidateHz > 0.0 && !occupied(candidateHz)) return candidateHz;
    }
    return std::nullopt;
}

TunePowerResult ComputeTunePower(int tunePowerPercent) {
    // Real bug found 2026-09-12 (user-reported: "0-50 does very little,
    // 50-65 is too much" on TX Power/TUNE/2-Tone alike - all three call
    // this same function, and PTT/2-Tone only ever use driveLevel, never
    // toneMagnitude). The formula this replaced was a two-branch drive
    // scale written for other radios and clamped to the HL2's 0-15
    // register as a crash-safety patch, never recalibrated: every percent
    // <=51 gave driveLevel=0 (a dead zone over half the control), the
    // whole register was crammed into 52-61, and >=62 pinned at 15.
    // 2026-09-12 fix: map the full 0-100 range evenly onto the 4-bit
    // register so all 16 hardware steps are reachable (~6.25 percent per
    // step).
    //
    // 2026-09-25 (user: use our own maths rather than another app's): the
    // TUNE tone magnitude is now this project's own design too. The
    // previous (percent+40)/100 rose to 1.4 at 100 percent - an over-scale
    // tone - because the original branch that capped it just below 1.0 was
    // lost in the 2026-09-12 rewrite. Now it rises linearly from 0.4 at 0
    // percent to exactly 1.0 (digital full scale) at 100 percent and never
    // exceeds 1.0. Because 0.4 + 0.6*p <= 0.4 + p for every p, the new
    // magnitude is never larger than the old one at any setting, so no
    // slider position can produce MORE RF than before (see the unit tests);
    // mid/high settings come out a little lower and 100 percent is a clean
    // full-scale tone. The percent is clamped to 0-100 first.
    const int percent = std::clamp(tunePowerPercent, 0, 100);
    const int driveLevel = static_cast<int>(std::lround(percent / 100.0 * 15.0));
    const double toneMagnitude =
        kTuneToneMinMagnitude + (kTuneToneMaxMagnitude - kTuneToneMinMagnitude) * (percent / 100.0);
    return {toneMagnitude, std::clamp(driveLevel, 0, 15)};
}

double ComputeAudioTaperGain(int percent) {
    if (percent <= 0) return 0.0;
    double p = std::clamp(percent, 0, 100) / 100.0;
    // (10^p - 1) / 9: the standard anti-log audio-taper approximation - 0
    // at p=0, exactly 1.0 (unity) at p=1, smoothly increasing in between
    // with no flat region and no cliff, unlike a raw linear multiplier.
    return (std::pow(10.0, p) - 1.0) / 9.0;
}

int ComputeN2adrLpfBit(uint32_t txFreqHz) {
    // Real ham-band edges, same values as kBands below - N2ADR's own
    // filter board pairs two adjacent ham bands per LPF stage (bit
    // covers BOTH ranges), unlike kBands' one-entry-per-band layout, so
    // this is deliberately a separate table rather than reusing kBands
    // directly. 11m CB (25.615-27.999MHz) uses the 12/10m LPF (bit 5) -
    // user instruction 2026-09-19 ("11m lpf should use the same as 10
    // meters"); it previously fell through to bypass, leaving CB
    // unfiltered. 6m+ still falls through to -1 (bypass) - the board has
    // no LPF stage for it.
    if (txFreqHz >= 1'800'000 && txFreqHz < 2'000'000) return 0;   // 160m
    if (txFreqHz >= 3'500'000 && txFreqHz < 4'000'000) return 1;   // 80m
    if ((txFreqHz >= 5'250'000 && txFreqHz < 5'450'000) ||
        (txFreqHz >= 7'000'000 && txFreqHz < 7'300'000)) return 2; // 60/40m
    if ((txFreqHz >= 10'100'000 && txFreqHz < 10'150'000) ||
        (txFreqHz >= 14'000'000 && txFreqHz < 14'350'000)) return 3; // 30/20m
    if ((txFreqHz >= 18'068'000 && txFreqHz < 18'168'000) ||
        (txFreqHz >= 21'000'000 && txFreqHz < 21'450'000)) return 4; // 17/15m
    if (txFreqHz >= 24'890'000 && txFreqHz < 29'700'000) return 5; // 12m + 11m CB + 10m (contiguous)
    return -1; // out of range - bypass (all LPF relays de-energized)
}

uint8_t ComputeN2adrGpioValue(uint32_t freqHz, bool transmitting, bool rxHpfEnabled) {
    uint8_t value = 0;
    const int lpfBit = ComputeN2adrLpfBit(freqHz);
    if (lpfBit >= 0) value |= static_cast<uint8_t>(1u << lpfBit);
    // 2.3MHz = the lowest pin-7-on band (120m); 160m (1.8-2.0MHz) is off.
    if (rxHpfEnabled && !transmitting && freqHz >= 2'300'000) value |= static_cast<uint8_t>(1u << 6);
    return value;
}

const std::array<Band, 11> kBands = {{
    // Every ham band now gets an explicit 1kHz Tuning Step default,
    // 2026-09-06 (user request) - previously 0.0 ("leave the operator's
    // current choice untouched") for every band except 11m CB, since only
    // 11m CB had actually been asked for at the time (see Band's own
    // DefaultTuneStepHz remarks, radio_constants.hpp).
    {"160m", 1'800'000, 2'000'000, 1'900'000, 1'000.0},
    {"80m", 3'500'000, 4'000'000, 3'750'000, 1'000.0},
    {"60m", 5'250'000, 5'450'000, 5'357'000, 1'000.0},
    {"40m", 7'000'000, 7'300'000, 7'200'000, 1'000.0},
    {"30m", 10'100'000, 10'150'000, 10'136'000, 1'000.0},
    {"20m", 14'000'000, 14'350'000, 14'250'000, 1'000.0},
    {"17m", 18'068'000, 18'168'000, 18'140'000, 1'000.0},
    {"15m", 21'000'000, 21'450'000, 21'300'000, 1'000.0},
    {"12m", 24'890'000, 24'990'000, 24'950'000, 1'000.0},
    // 5 kHz, 2026-09-06 (user request, explicit override) - was 10kHz
    // (real FM CB channel spacing - this band's own FM allocation steps in
    // 10kHz increments, unlike the tighter AM/SSB channelization elsewhere
    // on 11m).
    {"11m CB", 25'615'000, 27'999'000, 27'185'000, 5'000.0},
    {"10m", 28'000'000, 29'700'000, 28'400'000, 1'000.0},
    // 6m (50-54MHz) REMOVED 2026-08-27 - user-confirmed this real HL2's
    // own hardware doesn't cover it. Matches ComputeN2adrLpfBit's own
    // established finding just above (N2ADR filter board has no LPF
    // stage for 6m, fell through to bypass) - this was the only band in
    // the whole table that was never actually usable end-to-end.
}};

// See kBandPlanSegmentsIaru1's own header remarks (radio_constants.hpp) for
// the simplification rules, the per-region sourcing/confidence notes, and
// the caveat on re-verifying against the current published plan for your
// own region. 80m/40m's own Phone block runs all the way to kBands' real
// HighHz (4000/7300 kHz) rather than stopping at the traditional 3800/7200
// - both bands' own real allocation here already extends that far (see
// kBands above), and there's no distinct CW/data convention in that extra
// slice, so Phone is the closest honest fit rather than leaving an
// uncoloured gap.
const std::vector<BandSegment> kBandPlanSegmentsIaru1 = {
    // 160m (1810-2000 kHz)
    {1'810'000, 1'838'000, BandSegmentMode::Cw},
    {1'838'000, 1'843'000, BandSegmentMode::Data},
    {1'843'000, 2'000'000, BandSegmentMode::Phone},
    // 80m (3500-4000 kHz)
    {3'500'000, 3'570'000, BandSegmentMode::Cw},
    {3'570'000, 3'600'000, BandSegmentMode::Data},
    {3'600'000, 4'000'000, BandSegmentMode::Phone},
    // 40m (7000-7300 kHz)
    {7'000'000, 7'040'000, BandSegmentMode::Cw},
    {7'040'000, 7'050'000, BandSegmentMode::Data},
    {7'050'000, 7'300'000, BandSegmentMode::Phone},
    // 30m (10100-10150 kHz) - WARC, NO phone segment at all, see this
    // table's own header remarks.
    {10'100'000, 10'130'000, BandSegmentMode::Cw},
    {10'130'000, 10'150'000, BandSegmentMode::Data},
    // 20m (14000-14350 kHz)
    {14'000'000, 14'070'000, BandSegmentMode::Cw},
    {14'070'000, 14'100'000, BandSegmentMode::Data},
    {14'100'000, 14'350'000, BandSegmentMode::Phone},
    // 17m (18068-18168 kHz) - WARC, phone IS permitted here (unlike 30m).
    {18'068'000, 18'095'000, BandSegmentMode::Cw},
    {18'095'000, 18'109'000, BandSegmentMode::Data},
    {18'109'000, 18'168'000, BandSegmentMode::Phone},
    // 15m (21000-21450 kHz)
    {21'000'000, 21'070'000, BandSegmentMode::Cw},
    {21'070'000, 21'090'000, BandSegmentMode::Data},
    {21'090'000, 21'450'000, BandSegmentMode::Phone},
    // 12m (24890-24990 kHz) - WARC, phone permitted.
    {24'890'000, 24'915'000, BandSegmentMode::Cw},
    {24'915'000, 24'929'000, BandSegmentMode::Data},
    {24'929'000, 24'990'000, BandSegmentMode::Phone},
    // 10m (28000-29700 kHz) - the widest HF band; top ~700kHz is a real,
    // visually distinct FM/repeater segment, not just more phone.
    {28'000'000, 28'070'000, BandSegmentMode::Cw},
    {28'070'000, 28'225'000, BandSegmentMode::Data},
    {28'225'000, 29'000'000, BandSegmentMode::Phone},
    {29'000'000, 29'700'000, BandSegmentMode::Fm},
};

// IARU Region 2 (Americas) - synthesised from several US/ARRL-convention
// band-chart sources, see kBandPlanSegmentsIaru1's own header remarks for
// the honest confidence caveat (not cross-checked against the official
// IARU Region 2 PDF - this environment has no PDF text extractor). Region
// 2's own real convention generally runs a single combined "CW/Digital"
// zone at the bottom of each band rather than R1's separate CW-then-Data
// ordering - split proportionally below using the more granular figures
// where sourced (40m/80m/20m/10m), so the same 4-colour scheme still
// applies, not because a hard CW/Data line is independently confirmed at
// each of those exact split points.
const std::vector<BandSegment> kBandPlanSegmentsIaru2 = {
    // 160m (1800-2000 kHz)
    {1'800'000, 1'840'000, BandSegmentMode::Cw},
    {1'840'000, 2'000'000, BandSegmentMode::Phone},
    // 80m (3500-4000 kHz)
    {3'500'000, 3'580'000, BandSegmentMode::Cw},
    {3'580'000, 3'600'000, BandSegmentMode::Data},
    {3'600'000, 4'000'000, BandSegmentMode::Phone},
    // 40m (7000-7300 kHz)
    {7'000'000, 7'040'000, BandSegmentMode::Cw},
    {7'040'000, 7'175'000, BandSegmentMode::Data},
    {7'175'000, 7'300'000, BandSegmentMode::Phone},
    // 30m (10100-10150 kHz) - WARC, no phone, same as every region.
    {10'100'000, 10'130'000, BandSegmentMode::Cw},
    {10'130'000, 10'150'000, BandSegmentMode::Data},
    // 20m (14000-14350 kHz)
    {14'000'000, 14'070'000, BandSegmentMode::Cw},
    {14'070'000, 14'150'000, BandSegmentMode::Data},
    {14'150'000, 14'350'000, BandSegmentMode::Phone},
    // 17m (18068-18168 kHz) - WARC, phone permitted.
    {18'068'000, 18'095'000, BandSegmentMode::Cw},
    {18'095'000, 18'110'000, BandSegmentMode::Data},
    {18'110'000, 18'168'000, BandSegmentMode::Phone},
    // 15m (21000-21450 kHz)
    {21'000'000, 21'070'000, BandSegmentMode::Cw},
    {21'070'000, 21'200'000, BandSegmentMode::Data},
    {21'200'000, 21'450'000, BandSegmentMode::Phone},
    // 12m (24890-24990 kHz) - WARC, phone permitted.
    {24'890'000, 24'915'000, BandSegmentMode::Cw},
    {24'915'000, 24'930'000, BandSegmentMode::Data},
    {24'930'000, 24'990'000, BandSegmentMode::Phone},
    // 10m (28000-29700 kHz)
    {28'000'000, 28'070'000, BandSegmentMode::Cw},
    {28'070'000, 28'300'000, BandSegmentMode::Data},
    {28'300'000, 29'000'000, BandSegmentMode::Phone},
    {29'000'000, 29'700'000, BandSegmentMode::Fm},
};

// IARU Region 3 (Asia-Pacific) - only 40m/20m had real sourced figures at
// the time this was written; every OTHER band below reuses Region 1's own
// boundaries verbatim as a stated approximation (see
// kBandPlanSegmentsIaru1's own header remarks) rather than an
// independently confirmed Region 3 figure - re-verify against your own
// country's published plan before relying on this.
const std::vector<BandSegment> kBandPlanSegmentsIaru3 = {
    // 160m - approximated from Region 1 (not independently sourced).
    {1'810'000, 1'838'000, BandSegmentMode::Cw},
    {1'838'000, 1'843'000, BandSegmentMode::Data},
    {1'843'000, 2'000'000, BandSegmentMode::Phone},
    // 80m - approximated from Region 1 (not independently sourced).
    {3'500'000, 3'570'000, BandSegmentMode::Cw},
    {3'570'000, 3'600'000, BandSegmentMode::Data},
    {3'600'000, 3'900'000, BandSegmentMode::Phone},
    // 40m (7000-7200 kHz) - real sourced figures.
    {7'000'000, 7'025'000, BandSegmentMode::Cw},
    {7'025'000, 7'040'000, BandSegmentMode::Data},
    {7'040'000, 7'200'000, BandSegmentMode::Phone},
    // 30m - WARC, no phone, same as every region (not independently
    // sourced for Region 3 specifically, but this boundary is a worldwide
    // treaty restriction, not a regional variation).
    {10'100'000, 10'130'000, BandSegmentMode::Cw},
    {10'130'000, 10'150'000, BandSegmentMode::Data},
    // 20m (14000-14350 kHz) - real sourced figures.
    {14'000'000, 14'070'000, BandSegmentMode::Cw},
    {14'070'000, 14'112'000, BandSegmentMode::Data},
    {14'112'000, 14'350'000, BandSegmentMode::Phone},
    // 17m - approximated from Region 1 (not independently sourced).
    {18'068'000, 18'095'000, BandSegmentMode::Cw},
    {18'095'000, 18'109'000, BandSegmentMode::Data},
    {18'109'000, 18'168'000, BandSegmentMode::Phone},
    // 15m - approximated from Region 1 (not independently sourced).
    {21'000'000, 21'070'000, BandSegmentMode::Cw},
    {21'070'000, 21'090'000, BandSegmentMode::Data},
    {21'090'000, 21'450'000, BandSegmentMode::Phone},
    // 12m - approximated from Region 1 (not independently sourced).
    {24'890'000, 24'915'000, BandSegmentMode::Cw},
    {24'915'000, 24'929'000, BandSegmentMode::Data},
    {24'929'000, 24'990'000, BandSegmentMode::Phone},
    // 10m - approximated from Region 1 (not independently sourced).
    {28'000'000, 28'070'000, BandSegmentMode::Cw},
    {28'070'000, 28'225'000, BandSegmentMode::Data},
    {28'225'000, 29'000'000, BandSegmentMode::Phone},
    {29'000'000, 29'700'000, BandSegmentMode::Fm},
};

const std::vector<BandSegment>& BandPlanSegmentsForRegion(BandPlanRegion region) {
    // Extended (No Limits), 2026-10-02 (user: "have the frequency band that
    // shows the different modes also display when using extended (no
    // limits) for regions") - reverses this function's own prior behavior
    // of returning no segments at all for Extended (see this header's own
    // remarks, still accurate for every OTHER part of that rationale: this
    // was never an enforced restriction for any region, only a reference
    // overlay). Extended now shows Region 1's own segments (the
    // best-sourced of the three) as that reference, same as picking Region
    // 1 directly - "no limits" means nothing here restricts the operator,
    // not that the ruler should go blank.
    switch (region) {
        case BandPlanRegion::Iaru1: return kBandPlanSegmentsIaru1;
        case BandPlanRegion::Iaru2: return kBandPlanSegmentsIaru2;
        case BandPlanRegion::Iaru3: return kBandPlanSegmentsIaru3;
        case BandPlanRegion::Extended: return kBandPlanSegmentsIaru1;
    }
    return kBandPlanSegmentsIaru1;
}

const std::array<Band, 14> kSwlBands = {{
    {"L/MW", 148'500, 1'606'500, 1'000'000},
    {"120m", 2'300'000, 2'495'000, 2'400'000},
    {"90m", 3'200'000, 3'400'000, 3'300'000},
    {"61m", 4'750'000, 5'060'000, 4'900'000},
    {"49m", 5'900'000, 6'200'000, 6'000'000},
    {"41m", 7'200'000, 7'450'000, 7'300'000},
    {"31m", 9'400'000, 9'900'000, 9'600'000},
    {"25m", 11'600'000, 12'100'000, 11'800'000},
    {"22m", 13'570'000, 13'870'000, 13'700'000},
    {"19m", 15'100'000, 15'800'000, 15'400'000},
    {"16m", 17'480'000, 17'900'000, 17'700'000},
    {"14m", 18'900'000, 19'020'000, 18'950'000},
    {"13m", 21'450'000, 21'850'000, 21'600'000},
    {"11m", 25'670'000, 26'100'000, 25'900'000},
}};

const std::array<Band, 5> kVhfBands = {{
    {"6m", 50'000'000, 52'000'000, 50'150'000, 1000.0},
    {"4m", 70'000'000, 70'500'000, 70'450'000, 5000.0},
    {"2m", 144'000'000, 146'000'000, 145'500'000, 5000.0},
    {"70cm", 430'000'000, 440'000'000, 433'500'000, 5000.0},
    {"PMR446", 446'000'000, 446'200'000, 446'006'250, 0.0},   // channel 1; 12.5 kHz channels, so the tuning step is left alone
}};

int FirstVhfComboIndex() { return static_cast<int>(kBands.size() + kSwlBands.size() - 1); }

int VhfComboIndexForFreq(uint32_t hz) {
    for (size_t i = 0; i < kVhfBands.size(); ++i) {
        if (hz >= kVhfBands[i].LowHz && hz <= kVhfBands[i].HighHz) return FirstVhfComboIndex() + static_cast<int>(i);
    }
    return -1;
}

const Band* BandForComboIndex(int index) {
    if (index < 0) return nullptr;
    const auto i = static_cast<size_t>(index);
    if (i < kBands.size()) return &kBands[i];
    // kSwlBands[0] is L/MW, left out of the dropdown: combo entry kBands.size() is kSwlBands[1].
    const size_t swl = i - kBands.size() + 1;
    if (swl < kSwlBands.size()) return &kSwlBands[swl];
    const size_t vhf = swl - kSwlBands.size();
    return vhf < kVhfBands.size() ? &kVhfBands[vhf] : nullptr;
}

int ShortwaveComboIndexForFreq(uint32_t hz) {
    for (size_t i = 1; i < kSwlBands.size(); ++i) {
        if (hz >= kSwlBands[i].LowHz && hz <= kSwlBands[i].HighHz) return static_cast<int>(kBands.size() + i - 1);
    }
    return -1;
}

bool IsShortwaveBroadcastFrequency(uint32_t hz) { return ShortwaveComboIndexForFreq(hz) >= 0; }

std::vector<BandSegment> BandPlanSegmentsForRuler(BandPlanRegion region, double rulerMinHz, double rulerMaxHz) {
    std::vector<BandSegment> segments = BandPlanSegmentsForRegion(region);
    if (rulerMaxHz > rulerMinHz && IsShortwaveBroadcastFrequency(static_cast<uint32_t>((rulerMinHz + rulerMaxHz) / 2.0))) {
        // Label text must outlive the returned segments: keep it in a function-local table built once.
        static const std::array<std::string, 14> labels = [] {
            std::array<std::string, 14> out;
            for (size_t i = 0; i < out.size(); ++i) out[i] = kSwlBands[i].Name.toStdString();
            return out;
        }();
        for (size_t i = 1; i < kSwlBands.size(); ++i) {
            segments.push_back({kSwlBands[i].LowHz, kSwlBands[i].HighHz, BandSegmentMode::Broadcast, labels[i].c_str()});
        }
    }
    return segments;
}

uint8_t StandardOcMask(bool hfTable, size_t bandIdx, bool tx) {
    if (hfTable) {
        if (bandIdx >= kBands.size()) return 0;
        return ComputeN2adrGpioValue(kBands[bandIdx].DefaultHz, tx, /*rxHpfEnabled=*/true);
    }
    if (bandIdx >= kSwlBands.size() || tx) return 0;
    // SWL rows: only the Rx HPF pin (7), no LPF pins - see the header remarks.
    return ComputeN2adrGpioValue(kSwlBands[bandIdx].DefaultHz, false, true) & 0x40;
}

std::optional<std::pair<double, double>> MaidenheadToLatLon(const QString& locator) {
    const QString loc = locator.trimmed().toUpper();
    const int n = static_cast<int>(loc.size());
    if (n != 4 && n != 6 && n != 8) return std::nullopt;

    auto letter = [&loc](int i, int lastLetter) -> int { // 0-based letter index, or -1 if out of range
        const int v = loc[i].unicode() - u'A';
        return (v >= 0 && v <= lastLetter) ? v : -1;
    };
    auto digit = [&loc](int i) -> int {
        const int v = loc[i].unicode() - u'0';
        return (v >= 0 && v <= 9) ? v : -1;
    };

    // Field (A-R), square (0-9), then optional subsquare (A-X) and extended square (0-9).
    const int fieldLon = letter(0, 17), fieldLat = letter(1, 17);
    const int squareLon = digit(2), squareLat = digit(3);
    if (fieldLon < 0 || fieldLat < 0 || squareLon < 0 || squareLat < 0) return std::nullopt;

    double lon = -180.0 + fieldLon * 20.0 + squareLon * 2.0;
    double lat = -90.0 + fieldLat * 10.0 + squareLat * 1.0;
    double cellLon = 2.0, cellLat = 1.0;

    if (n >= 6) {
        const int subLon = letter(4, 23), subLat = letter(5, 23);
        if (subLon < 0 || subLat < 0) return std::nullopt;
        cellLon = 2.0 / 24.0;
        cellLat = 1.0 / 24.0;
        lon += subLon * cellLon;
        lat += subLat * cellLat;
    }
    if (n == 8) {
        const int extLon = digit(6), extLat = digit(7);
        if (extLon < 0 || extLat < 0) return std::nullopt;
        cellLon /= 10.0;
        cellLat /= 10.0;
        lon += extLon * cellLon;
        lat += extLat * cellLat;
    }
    return std::make_pair(lat + cellLat / 2.0, lon + cellLon / 2.0);
}

} // namespace hl2::gui
