#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include <QString>

#include "hl2/protocol/radio_model.hpp"
#include "hl2/wdsp/wdsp_channel.hpp"
#include "hl2/wdsp/wdsp_tx_channel.hpp"

// GUI-parity port, 2026-08-13 - these constants/helpers used to live in an
// anonymous namespace at the top of main_window.cpp, where only BuildUi's
// own single giant function body could see them. Phase 2 of the GUI
// parity port (see docs/architecture.md and the plan this session followed)
// splits that one function's dock-construction code out into per-window
// classes (ReceiverPanel, SettingsWindow, CfcConfigWindow, ...) living in
// their own .cpp files - every one of those needs the SAME band table/TX-EQ
// ladder/CFC node defaults/DEXP defaults/TX-filter-edge math main_window.cpp
// itself still needs too (ConnectWorker, OnBandSelected, OnTxModeChanged,
// OnMeterTimerTick, etc.). Pulled out verbatim (same values, same sourcing
// documented in each block below) into this one shared header+.cpp pair
// rather than duplicated per file or left unreachable in an anonymous
// namespace - a pure code-move, no value changed.
namespace hl2::gui {

// TX bandpass edges - see main_window.cpp's own git history
// (2026-08-02 through 2026-08-08) for the full real-hardware-sourcing story
// behind every constant below (CW/Digital/AM/FM defaults from a comparable
// real SSB transceiver's own filter edges, USB/LSB from an active
// "SSB 3.3k CFC"-style TX profile).
constexpr double kTxLowEdgeOffsetHz = 100.0;
constexpr double kTxSsbLowEdgeOffsetHz = 70.0;
// kTxSsbWidthWideHz (3980.0, the old "Wide" combo preset) removed
// 2026-09-27 (user: "remove the wide 3.98 kHz and add 2.4kHZ and 2.7
// kHz") - no longer referenced anywhere; the combo's own new default is
// a plain 2700.0 literal (main_window.cpp/settings_window.cpp).
constexpr double kTxSsbWidthNarrowHz = 1800.0;
constexpr double kTxCwWidthHz = 150.0;
constexpr double kTxDigitalWidthHz = 2900.0;
constexpr double kAmFmHalfWidthHz = 3000.0;

[[nodiscard]] std::pair<double, double> ComputeTxFilterEdges(hl2::wdsp::TxMode mode, double ssbWidthHz);
/// The highest audio frequency sent on FM: the TX AF Filter's top, never above kAmFmHalfWidthHz (the signal is never wider than
/// that), nor above half the CB FM bandwidth while CB settings are in use.
[[nodiscard]] double FmTxAudioHighHz(double afHighHz, std::optional<double> cbBandwidthHz);
/// The FM transmit audio range in force, for marking on a display: the above and the TX AF Filter's bottom, narrowed by the
/// pre-emphasis edges while pre-emphasis is on (it passes nothing outside them).
[[nodiscard]] std::pair<double, double> FmTxAudioPassband(double afLowHz, double afHighHz, std::optional<double> cbBandwidthHz,
                                                          bool preEmphasis, double preLowHz, double preHighHz);
[[nodiscard]] bool IsSsbMode(hl2::wdsp::TxMode mode);

/// VAC "Auto Enable for Digital modes", 2026-08-17 (a virtual-audio-cable
/// auto-enable setting) - true for RxMode::DigU/DigL, the two modes this
/// app's own RxMode enum designates as digital.
[[nodiscard]] bool IsDigitalRxMode(hl2::wdsp::RxMode mode);

/// Receive mode to select when tuning to a DX Cluster / map / waterfall spot (a click, or DX Cluster Auto-tune),
/// 2026-09-25 (user: "when im selecting some frequencies the app is changing the mode from LSB or USB to DIGU or
/// DIGL"). `spotMode` is the spot's mode text ("USB", "FT8", "" ...). Digital labels (FT8/FT4/RTTY/PSK/WSPR/... - any
/// text that isn't USB/LSB/AM/FM/CW) map to DIGU, but a spot must never pull the operator OUT of a voice sideband
/// into a digital mode, so while `currentMode` is USB or LSB those keep the current mode. A spot with no mode text at
/// all changes nothing. Everything else behaves as before (USB/LSB/AM/FM/CW spots switch to that mode).
[[nodiscard]] hl2::wdsp::RxMode RxModeForSpot(const QString& spotMode, hl2::wdsp::RxMode currentMode);

/// TX-side twin of IsDigitalRxMode, 2026-09-04 (FreeDV plan) - true for
/// TxMode::DigU/DigL. FreeDV's own mode gating needs the TX half too
/// (VAC auto-enable never did - RX mode alone was always sufficient
/// there), so this is new rather than a pre-existing gap.
[[nodiscard]] bool IsDigitalTxMode(hl2::wdsp::TxMode mode);

// RX filter width real default (Hz) - a reasonable general voice-mode
// passband width, and preset list spanning narrow CW through wide AM.
// Genuinely separate from TX's own kTxSsbWidthWideHz/NarrowHz (user,
// 2026-08-15: "rx bandwidth should be seprate from tx audio bandwitdh") -
// independent control, independent persisted setting.
//
// 2026-08-23 - briefly changed to 2964 (matching a comparable transceiver's
// real value exactly, paired with ComputeRxFilterEdges's own low-edge
// constant) then REVERTED same day when the RX1 crackling/S9+50 regression reappeared
// right after - see that function's own remarks (radio_constants.cpp)
// for the full story. Not confirmed as the actual cause, reverted as the
// safe first move.
constexpr int kRxFilterWidthDefaultHz = 2700;
// 3.5, 4, 4.5 and 5 kHz added 2026-11-29 (user), as the transmit list already had them.
// 15 and 20 kHz added 2026-10-20 (user: receive and transmit bandwidth must open to 20 kHz)
constexpr std::array<int, 14> kRxFilterWidthPresetsHz = {200, 500, 1'000, 1'800, 2'400, 2'700, 3'000, 3'500, 4'000, 4'500, 5'000,
                                                          10'000, 15'000, 20'000};

// RX filter edges, in WDSP's own real native sign convention (negative =
// below center = LSB, positive = above center = USB - confirmed directly
// from RXA.c's create_rxa, see RxChannel::SetFilterBandwidth's own
// remarks for the full construction-time evidence). Fed straight through
// to RxChannel::SetFilterBandwidth with no further negation.
[[nodiscard]] std::pair<double, double> ComputeRxFilterEdges(hl2::wdsp::RxMode mode, double widthHz);

/// Where the "+MNF" button puts a new manual notch, 2026-09-25 (this project's own rules, written from a description
/// of what the operator wants: the notch lands on the audio they are listening to). `vfoHz` is the receiver's
/// tuned frequency, `existingHz` the receiver's current absolute notch frequencies.
///  * SSB/digital: the middle of the receive passband (VFO frequency plus the passband's centre offset), rounded to a
///    whole Hz - so the notch is on the audible signal, not on the carrier side of the sideband.
///  * CW: the VFO frequency itself (the CW passband is centred on the pitch already).
///  * Symmetric passbands (AM/FM/SAM/DSB): the centre is the carrier, where a notch would just remove the carrier,
///    so one quarter of the filter width above it is used instead.
/// If that spot is already occupied (an existing notch within 10 Hz) the next free spot is used, searching outward in
/// steps of `notchWidthHz` on alternating sides (+1, -1, +2, -2, ...). Returns nullopt only if no free positive
/// frequency turns up within 200 candidates.
[[nodiscard]] std::optional<double> NewNotchFrequencyHz(double vfoHz, hl2::wdsp::RxMode mode, double filterWidthHz,
                                                        double notchWidthHz, const std::vector<double>& existingHz);

/// Centre of a Maidenhead locator (4, 6 or 8 characters, e.g. "IO91wm"; case-insensitive) as {latitude, longitude} in
/// degrees. Returns nullopt for anything that is not a valid locator (wrong length, letters outside A-R / A-X,
/// digits out of place). Used for the operator's home-location setting.
[[nodiscard]] std::optional<std::pair<double, double>> MaidenheadToLatLon(const QString& locator);

// N2ADR HL2 filter companion board - real bit mapping confirmed 2026-08-16
// directly from the board's own schematic (n2adr.sch, softerhardware/
// Hermes-Lite2 GitHub repo): U1 is a real MCP23008 I2C GPIO expander
// (address 0x20, matching the Hermes-Lite2 wiki's own device table)
// driving relays K1-K7 through a ULN2003 Darlington array - GP0=Band1
// (160m LPF) through GP5=Band6 (12/10m LPF), GP6=Band7 (3MHz Rx HPF,
// kept as a separate manual toggle in the GUI - the schematic's own
// silkscreen note says this relay defaults DE-energized="in line", the
// opposite convention from the LPF bank's own de-energized="bypassed",
// so it's not something safe to tie to TX frequency the same way).
// Returns the LPF bit index (0-5) for txFreqHz, or -1 if out of the
// filter board's own covered range (6m and above, or below 160m) - the
// caller should send an all-zero LPF byte in that case (every LPF relay
// de-energized = bypassed, matching the schematic's own documented
// default/safe state).
[[nodiscard]] int ComputeN2adrLpfBit(uint32_t txFreqHz);

// Full N2ADR GPIO byte: the LPF bit from ComputeN2adrLpfBit, plus bit 6
// (the 3MHz Rx HPF relay, "OC pin 7").
//
// POLARITY CORRECTED 2026-09-19 against a real working N2ADR-filter setup
// (a known-good live configuration matching the board's own "N2ADR Filter"
// preset behavior): bit 6 SET = HPF IN LINE. Pin 7 is set on RECEIVE for
// every band from 120m up, left OFF on 160m, and OFF on every transmit
// row. (An earlier reading of the schematic silkscreen had this backwards,
// which put the HPF in line on 160m - do not "fix" it back.)
//
// So bit 6 = rxHpfEnabled && !transmitting && freq >= 2.3MHz.
[[nodiscard]] uint8_t ComputeN2adrGpioValue(uint32_t freqHz, bool transmitting, bool rxHpfEnabled);

// Standard OC Control grid (the J6 pin matrix in Settings > Radio Options),
// i.e. the "N2ADR Filter" preset, 2026-09-19: returns the 7-bit RX or TX
// pin mask for one band row. Derived from ComputeN2adrGpioValue so the OC
// grid and the I2C filter select can never disagree - which also makes 11m
// CB identical to 10m (12/10m LPF, pin 6, plus pin 7 on RX). hfTable
// selects kBands vs kSwlBands: SWL rows only ever carry pin 7 on RX (the
// Rx HPF).
[[nodiscard]] uint8_t StandardOcMask(bool hfTable, size_t bandIdx, bool tx);

// TUNE / TX Power / 2-Tone power maths - this project's OWN design (rewritten 2026-09-25; no longer derived from
// any other application's formula). A 0-100 "power percent" is turned into two things:
//   * driveLevel - the Hermes Lite 2's 4-bit drive register (0-15), spread evenly across the whole percent range so
//     every one of the 16 hardware steps is reachable (this is what TX Power, TUNE and 2-Tone all use);
//   * toneMagnitude - the TUNE tone's digital amplitude (TUNE only), rising linearly from kTuneToneMinMagnitude at
//     0 percent to kTuneToneMaxMagnitude at 100 percent. It never exceeds 1.0 (digital full scale), so 100 percent is
//     the cleanest maximum the radio can produce rather than an over-scale tone.
// Safety property (unit-tested): the new tone magnitude is never larger than the previous formula's at any percent,
// so no slider position produces more RF than it did before this rewrite.
inline constexpr double kTuneToneMinMagnitude = 0.4;
inline constexpr double kTuneToneMaxMagnitude = 1.0;
struct TunePowerResult {
    double toneMagnitude;
    int driveLevel;
};
[[nodiscard]] TunePowerResult ComputeTunePower(int tunePowerPercent);

// RX AF Volume sliders (RX1/RX2/touch console) previously fed their raw
// 0-100 percent straight to WasapiPlayer::SetVolume as a LINEAR amplitude
// multiplier - real audio-engineering antipattern (a linear-amplitude
// fader's perceived loudness change is backwards from how a smooth volume
// control should feel: bunched up at the low end of travel, almost nothing
// near the top). Same 2026-09-12 "sliders need smoother steps across their
// range" finding as ComputeTunePower's own fix, applied to this control's
// own real cause instead. Standard "audio taper" curve (anti-log pot
// approximation, matching what physical audio-taper potentiometers do in
// hardware mixers): percent=0 is exact silence, percent=100 is exact unity
// gain, and every step in between grows smoothly - not the drive-register
// dead-zone/cliff shape ComputeTunePower had, just a plain even curve.
[[nodiscard]] double ComputeAudioTaperGain(int percent);

// TX Graphic EQ - TxChannel::SetEqProfile wants exactly 10 caller-supplied
// band frequencies (unlike RX EQ, which fixes its own ISO ladder
// internally). Real values from an active "SSB 3.3k CFC" TX profile,
// 2026-08-03.
constexpr std::array<double, 10> kTxEqFrequenciesHz = {30, 70, 300, 500, 1000, 2000, 3000, 4000, 5000, 6000};
// Fresh-install default (2026-10-10, user: "make the tx eq flat and mic gain zero"): every band 0 dB, preamp 0 dB, EQ off. The earlier shaped
// "SSB 3.3k CFC" curve was {-9, -6, -4, -3, -2, -1, -1, -1, -2, -2} with a +4 dB preamp; the TX Mic Wizard sets a curve for the operator's voice.
constexpr std::array<double, 10> kTxEqDefaultGainsDb = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
constexpr double kTxEqDefaultPreampDb = 0.0;

// RX EQ - the real ISO-standard 10-band ladder is FIXED internally by
// WDSP's own SetRXAGrphEQ10 - used here only for the GUI's own frequency
// column labels. Real default is flat, all 0dB (see each gain spinbox's
// own construction site).
constexpr std::array<double, 10> kRxEqFrequenciesHz = {32, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};

// TX CFC (Compression Frequency Companding) node defaults - real bug fixed
// 2026-08-24 (TX audio investigation, "amp sees high SWR and locks out,
// not happening on comparable transceivers"): the 2026-08-09 "correction"
// below decoded the WRONG field - `CFCParaEQData` is a base64+gzip-compressed
// blob that turned out to be unrelated/stale, while the REAL per-node
// values live in plain, uncompressed XML tags right next to it
// (CFCEqFreq0-9/CFCPreComp0-9/CFCPostEqGain0-9) in the same active
// "SSB 3.3k CFC" TX profile - never noticed until this investigation
// re-read the raw database.xml directly instead of trusting the earlier
// decode. The placeholder even-spacing + all-zero comp/posteq values
// below meant CFC was technically "enabled" but doing ZERO real
// compression at every node (confirmed live: WDSP's own CfcGain meter
// read flat 0 through an entire PTT transmission) - every voice peak
// went straight through to ALC's own hard near-full-scale ceiling
// uncontrolled, a real, plausible mechanism for splatter triggering an
// amplifier's SWR protection. 10 nodes - matches MainWindow::CfcNodeCount
// (kept as a literal here, not a reference to that constant, to avoid
// this shared header depending on main_window.hpp).
constexpr int kCfcNodeCount = 10;
constexpr std::array<double, kCfcNodeCount> kCfcDefaultFrequenciesHz = {50, 150, 300, 500, 750, 1250, 1750, 2000, 2600, 3350};
constexpr std::array<double, kCfcNodeCount> kCfcDefaultCompDb = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
constexpr std::array<double, kCfcNodeCount> kCfcDefaultPostEqDb = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
constexpr double kCfcDefaultWeight = 4.0;

// TX DEXP (downward expander/noise gate) real live defaults - see
// main_window.cpp's own git history (2026-08-04) for the full real
// dB->WDSP-native conversion story.
constexpr bool kDexpDefaultEnabled = false;   // off on a fresh install (user, 2026-10-12)
constexpr double kDexpDefaultDetectorTauMs = 20.0;
constexpr double kDexpDefaultAttackMs = 2.0;
constexpr double kDexpDefaultReleaseMs = 266.0;
constexpr double kDexpDefaultHoldMs = 500.0;
constexpr double kDexpDefaultExpansionRatio = 3.1623; // 10^(10dB/20)
constexpr double kDexpDefaultHysteresisRatio = 0.7943; // 10^(-2.0dB/20)
constexpr double kDexpDefaultAttackThreshold = 0.0794; // 10^(-22dB/20)
constexpr bool kDexpDefaultFilterEnabled = true;
constexpr double kDexpDefaultFilterLowHz = 500.0;
constexpr double kDexpDefaultFilterHighHz = 1500.0;
constexpr bool kDexpDefaultLookAheadEnabled = true;
constexpr double kDexpDefaultLookAheadMs = 60.0;

// Band selector - this
// user's own real edges/defaults (see main_window.cpp's own git history,
// 2026-07-27, for why this is deliberately NOT a generic band plan).
struct Band {
    QString Name;
    uint32_t LowHz;
    uint32_t HighHz;
    uint32_t DefaultHz;
    // Tuning Step to switch to on band select, 2026-08-27 (user request:
    // "step setting for tuning frequency on 11 meters fm"), extended to
    // every band 2026-09-06 (user request: 11m CB -> 5kHz, every other
    // band -> 1kHz). 0 would leave the operator's own current Tuning Step
    // choice untouched, but every real kBands entry now sets an explicit
    // value - the 0.0 default here only matters for a hypothetical future
    // band nobody's assigned one to yet. Must match one of
    // _tuneStepCombo's own real Hz values (receiver_panel.cpp) or
    // OnBandSelected's own findData lookup silently no-ops.
    double DefaultTuneStepHz = 0.0;
};

// 2026-08-27 - 6m (50-54MHz) removed: user-confirmed this real HL2's own
// hardware doesn't cover it (also matches ComputeN2adrLpfBit's own
// established finding that the N2ADR filter board has no LPF stage for
// 6m - it fell through to bypass, unlike every other band here).
extern const std::array<Band, 11> kBands;

// Band plan mode segments (ruler colour bars), 2026-09-28 (user: "add band
// markers to the rulers i need coloured bars to show ssb, data etc", then
// "IARU Regions can we add those so the user can select the band plan for
// their country but also keep an option to use extended mode with no
// limits"). Deliberately a SEPARATE table from kBands above, same "one
// table per real use, not a shared everything-struct" precedent
// kSwlBands/the N2ADR LPF table already establish here - kBands only ever
// needed whole-band edges/defaults, this needs sub-band mode ranges, a
// genuinely different shape.
//
// Simplified to 3 real mode blocks per band (CW / Data-digimodes /
// SSB-phone), plus FM for the top of 10m where a real, visually distinct
// FM/repeater segment exists - narrow real-world carve-outs within each
// block (beacon sub-bands, SSTV/DV pockets, contest-preferred windows) are
// folded into whichever neighbouring block they sit closest to rather than
// drawn as their own sliver, since this is a glanceable ruler overlay, not
// a regulatory reference.
//
// Three real regions, selectable in Settings ("Band Plan" combo,
// settings_window.cpp), plus a 4th "Extended (No Limits)" choice for an
// operator with no sub-band restrictions of their own (a Full/Extra-class
// licence, for example). It's purely a reference overlay either way -
// nothing here has ever restricted TX/RX, only coloured the ruler - so
// 2026-10-02 (user: "have the frequency band that shows the different
// modes also display when using extended") BandPlanSegmentsForRegion
// started returning Region 1's own segments for Extended too, rather than
// an empty list: "no limits" means nothing restricts the operator, it was
// never meant to mean the ruler goes blank.
//
// Sourcing/confidence, honestly stated rather than overclaimed: IARU
// Region 1 (kBandPlanSegmentsIaru1, the plan the UK/RSGB follows) is the
// best-sourced of the three, cross-checked segment-by-segment. Region 2
// (kBandPlanSegmentsIaru2, the Americas) is synthesised from several
// US/ARRL-convention band-chart sources (the official IARU Region 2 PDF
// itself couldn't be parsed from this environment - no PDF text extractor
// available) - reasonably representative of typical General/Advanced/
// Extra-class conventions, not independently cross-checked segment by
// segment. Region 3 (kBandPlanSegmentsIaru3, Asia-Pacific) only had real
// sourced figures for 40m/20m at the time this was written; every other
// band in that table REUSES Region 1's own boundaries as a stated
// approximation (Region 1 and Region 3 band plans share the same old-ITU-
// derived CW/Data/Phone structure, unlike Region 2's often simpler split),
// not a verified Region 3 figure. All three - and Region 1 itself - are a
// display convenience, not a regulatory reference; IARU/national societies
// revise these periodically, so re-verify against the current published
// plan for your own region before relying on this for compliance.
//
// 30m (WARC) genuinely has NO phone segment at all in any region - that's
// a worldwide treaty restriction, not a simplification, so it deliberately
// has no SSB entry in any of the three tables below. 17m/12m are WARC
// bands too but DO permit phone, same as any other HF band, unlike 30m.
//
// 60m and 11m CB are deliberately absent from every region - 60m's real
// allocation is a separate irregular/historically-channelized case (and
// varies significantly by country, more so than the other HF bands) this
// table doesn't try to represent, and 11m CB has no CW/data/phone
// band-plan structure in this sense at all (AM/FM/SSB channels, not
// continuous mode segments) - no entries here means no coloured bars draw
// for either, rather than drawing something potentially misleading.
enum class BandSegmentMode : uint8_t { Cw, Data, Phone, Fm, Broadcast };

struct BandSegment {
    uint32_t LowHz;
    uint32_t HighHz;
    BandSegmentMode Mode;
    const char* Label = nullptr; // drawn instead of the mode's own label when set (shortwave broadcast bands carry their band name)
};

enum class BandPlanRegion : uint8_t { Iaru1, Iaru2, Iaru3, Extended };

extern const std::vector<BandSegment> kBandPlanSegmentsIaru1;
extern const std::vector<BandSegment> kBandPlanSegmentsIaru2;
extern const std::vector<BandSegment> kBandPlanSegmentsIaru3;

// Single lookup every ruler renderer calls instead of touching the three
// tables above directly - always returns a real reference (never null/
// optional), so every call site's existing "iterate the segments" loop
// just works with no special-casing of its own needed, Extended included
// (see this enum's own remarks for what it returns and why).
[[nodiscard]] const std::vector<BandSegment>& BandPlanSegmentsForRegion(BandPlanRegion region);

// Settings combo display text - shared so the persisted int and the
// visible label can never drift apart the way two independently-typed
// string lists could.
[[nodiscard]] inline QString BandPlanRegionLabel(BandPlanRegion region) {
    switch (region) {
        case BandPlanRegion::Iaru1:    return QStringLiteral("IARU Region 1 (Europe/Africa/Middle East)");
        case BandPlanRegion::Iaru2:    return QStringLiteral("IARU Region 2 (Americas)");
        case BandPlanRegion::Iaru3:    return QStringLiteral("IARU Region 3 (Asia-Pacific)");
        case BandPlanRegion::Extended: return QStringLiteral("Extended (No Limits)");
    }
    return QString();
}

// Ruler colour for a band segment mode - shared by every spectrum ruler
// renderer (SpectrumWidget, OpenGLSpectrumRenderer, QRhiSpectrumRenderer)
// so the same mode always reads as the same colour everywhere. Chosen for
// contrast against the ruler's own black backing and against each other,
// not tied to any other gradient/theme in this app.
[[nodiscard]] constexpr std::array<uint8_t, 3> BandSegmentModeColor(BandSegmentMode mode) {
    switch (mode) {
        case BandSegmentMode::Cw:    return {0xE0, 0x40, 0x40}; // red
        case BandSegmentMode::Data:  return {0x40, 0xC0, 0x40}; // green
        case BandSegmentMode::Phone: return {0x40, 0x90, 0xE0}; // blue
        case BandSegmentMode::Fm:    return {0xB0, 0x50, 0xD0}; // purple
        case BandSegmentMode::Broadcast: return {0xD0, 0x90, 0x20}; // amber
    }
    return {0x80, 0x80, 0x80};
}

// Short label drawn on the segment bar itself, 2026-09-28 (user: "i see
// the different colours just no labels") - not constexpr (QString isn't),
// same non-constexpr precedent as every other QString-returning helper in
// this header already.
[[nodiscard]] inline QString BandSegmentModeLabel(BandSegmentMode mode) {
    switch (mode) {
        case BandSegmentMode::Cw:    return QStringLiteral("CW");
        case BandSegmentMode::Data:  return QStringLiteral("DATA");
        case BandSegmentMode::Phone: return QStringLiteral("SSB");
        case BandSegmentMode::Fm:    return QStringLiteral("FM");
        case BandSegmentMode::Broadcast: return QStringLiteral("BC");
    }
    return QString();
}

// Auto voice-mode-by-frequency, 2026-09-12 (user request: "when i switch
// bands can we have the mode auto switch to the correct mode for voice") -
// the standard convention every real transceiver follows: below 10MHz
// phone operation uses LSB, 10MHz and up uses USB. Deliberately narrow -
// only says which of USB/LSB is conventional at a frequency; callers
// (MainWindow::OnBandSelected) apply it ONLY when the current mode is
// already USB or LSB, never to override CW/AM/FM/Digital.
constexpr uint32_t kVoiceModeLsbUsbBoundaryHz = 10'000'000;
// 60m is the exception (2026-10-09, user: "when using the 60 m band default the mode to usb"): its channels (5.06 to 5.45 MHz) are USB only,
// by convention and by regulation, even though they are below 10 MHz.
constexpr uint32_t k60mLowHz = 5'060'000;
constexpr uint32_t k60mHighHz = 5'450'000;
[[nodiscard]] constexpr bool IsLsbVoiceFrequency(uint32_t freqHz) {
    if (freqHz >= k60mLowHz && freqHz <= k60mHighHz) return false;
    return freqHz < kVoiceModeLsbUsbBoundaryHz;
}

// Digital modes (2026-11-28). FT8, FT4, JTTY and the rest send their tones above the carrier, so they need the upper sideband: on a
// lower one they come out, and are heard, mirrored.
[[nodiscard]] bool IsUpperSidebandForDigital(hl2::wdsp::RxMode mode);
[[nodiscard]] bool IsUpperSidebandForDigital(hl2::wdsp::TxMode mode);
/// The mode to go back to when the digital decoders let a receiver go. A USB or LSB saved on one side of the voice convention comes
/// back as the other when the receiver has since moved to the other side (14 MHz to 7 MHz: LSB); anything else comes back as it was.
/// A frequency of 0 means not known.
[[nodiscard]] hl2::wdsp::RxMode RxModeToRestore(hl2::wdsp::RxMode saved, uint32_t savedHz, uint32_t nowHz);
/// Why FT8 or WSPR listening on RX2 may not transmit there (words that finish "... refused: "), or nullptr when it may. Their automatic
/// transmit then goes out on RX2's dial frequency, so Split and RIT (which also set the transmit frequency) have to be off.
[[nodiscard]] const char* DigitalRx2TxBlocker(bool rx2Running, bool splitOn, bool ritOn, uint32_t rx2Hz, bool rx2InHamBand, hl2::wdsp::RxMode rx2Mode);

/// The audio pitch the CW passband is centred on; Zero beat tunes a Morse note onto it.
inline constexpr double kRxCwPitchHz = 600.0;

/// The FM transmit deviation for a chosen "FM Deviation" figure (normal or CB). Never wider than 5000 Hz, normal
/// narrow-band FM and what the program always sent before 2026-11-29: the boxes go up to 15000 for listening.
inline constexpr double kMinTxFmDeviationHz = 1000.0;
inline constexpr double kMaxTxFmDeviationHz = 5000.0;
[[nodiscard]] constexpr double TxFmDeviationHz(double chosenHz) {
    return chosenHz < kMinTxFmDeviationHz ? kMinTxFmDeviationHz : (chosenHz > kMaxTxFmDeviationHz ? kMaxTxFmDeviationHz : chosenHz);
}

// PA Settings, 2026-08-21 (a Setup > PA Settings-style tab - "PA Gain
// By Band" table + "Watt Meter Trim") - HL2's own genuine forward-power
// bridge formula (raw ADC count -> volts across the ADC's own 3.3V/4095-
// count range, minus a small offset -> power dissipated across the
// board's real 1.5ohm forward-power bridge, see this session's own
// investigation of main_window.cpp's pre-existing OnMeterTimerTick
// forward-power block) was previously ungated/uncorrected - moved the
// two magic numbers it always used here so BOTH the live meter push AND
// the new PA Settings calibration UI's own "Capture Current Reading"
// button read the exact same physics constants, not two independently-
// typed copies.
constexpr double kForwardPowerBridgeOhms = 1.5;
constexpr int kForwardPowerAdcOffset = 6;

// Raw, UNCORRECTED forward power from a raw ADC count - the base physics
// formula alone, before either PA Settings correction is applied. Shared
// so a calibration "Capture" action and the live meter read the identical
// starting point.
//
// Multi-radio support, Phase 7 (2026-09-22) - `model` defaults to
// kHermesLite2Capabilities, so every existing call site (main_window.cpp's
// OnMeterTimerTick/AntennaSweepAdjustPower, settings_window.cpp's PA
// Settings "Capture Current Reading") keeps compiling and producing the
// EXACT same numbers with no change of their own - this app has never
// connected to anything but an HL2, and kHermesLite2Capabilities'
// referenceVoltageVolts/forwardPowerBridgeOhms/forwardPowerAdcOffset are
// the same 3.3/1.5/6 this function always used (radio_model_tests.cpp's
// own "match this app's existing hardcoded HL2 constants" case locks that).
// kForwardPowerBridgeOhms/kForwardPowerAdcOffset above stay as the
// canonical HL2 values other code (PA Settings calibration UI) still reads
// directly - not removed, just no longer the only path into this formula.
inline double RawForwardPowerWatts(int rawAdcCount, const hl2::protocol::RadioCapabilities& model = hl2::protocol::kHermesLite2Capabilities) {
    double volts = std::max(0, rawAdcCount - model.forwardPowerAdcOffset) / 4095.0 * model.referenceVoltageVolts;
    return volts * volts / model.forwardPowerBridgeOhms;
}

// Applies BOTH PA Settings corrections to a raw watts reading: a single
// global Watt Meter Trim factor (one known-reference calibration point,
// this app's own adaptation of a 10W/100W/200W multi-point calibration
// table style - HL2's real stock output range doesn't span that far, so
// one point is the meaningful equivalent), then a per-band PA Gain correction in dB
// (a real power ratio, 10^(dB/10), not a voltage ratio - this is
// correcting an already-computed WATTS value, not a raw voltage).
// bandGainDb defaults to 0.0 (no correction) for any band without its own
// override, or when the current frequency doesn't resolve to a real kBands
// entry at all.
inline double CorrectedForwardPowerWatts(double rawWatts, double trimFactor, double bandGainDb) {
    return rawWatts * trimFactor * std::pow(10.0, bandGainDb / 10.0);
}

// HL2-NATIVE reflected/reverse power, 2026-08-31 - genuinely distinct from
// the Amplifier panel's Juma-amp-sourced SWR (SwrTripMonitor's own input,
// TxMetersWindow's existing "SWR" meter reading `_amplifier->Current().Swr`
// in main_window.cpp) - that one measures the match the EXTERNAL amplifier
// sees, downstream of it. This measures the match at the HL2 board's OWN
// RF output, upstream of any amp - comparing the two tells the operator
// whether a mismatch sits before or after the amp. Decoded from
// IqPacketParser::TryDecodeReflectedPowerRaw (RADDR=0x02, AIN2 "PA reverse
// power" in Hermes/HL2 terms) - see that function's own remarks for the
// register-mapping evidence.
//
// Calibration formula/constants for the HL2 board's own real physical
// reflected-power coupler (traced 2026-08-31, cross-checked against a
// known-good working calibration for the same hardware model):
// bridge_volt=1.5, refvoltage=3.3, adc_cal_offset=6 - identical to
// kForwardPowerBridgeOhms/kForwardPowerAdcOffset above (same physical
// onboard coupler, opposite direction leg, same board model). Kept as
// separately-named constants
// rather than literally reusing the forward-power ones, so a future
// independent hardware characterization of the reverse leg (if it turns
// out to differ in practice) can diverge without touching the forward-
// power path at all.
constexpr double kHl2NativeReflectedPowerBridgeOhms = kForwardPowerBridgeOhms;
constexpr int kHl2NativeReflectedPowerAdcOffset = kForwardPowerAdcOffset;

// Raw, UNCORRECTED HL2-native reflected power from a raw ADC count - same
// formula shape as RawForwardPowerWatts above, own constants. Same Phase 7
// defaulted-`model` treatment - see RawForwardPowerWatts's own remarks.
// `band6m` (default false) applies a model's own sixMeterReflectedPowerBridgeOverrideOhms
// when set and true - this app's own kBands table has no 6m entry (HL2
// hardware doesn't cover it), so this parameter is never actually true in
// today's real usage, only future-proofing for a model that needs it.
inline double RawHl2NativeReflectedPowerWatts(
    int rawAdcCount, const hl2::protocol::RadioCapabilities& model = hl2::protocol::kHermesLite2Capabilities, bool band6m = false) {
    const double bridgeOhms = (band6m && model.sixMeterReflectedPowerBridgeOverrideOhms)
                                   ? *model.sixMeterReflectedPowerBridgeOverrideOhms
                                   : model.reflectedPowerBridgeOhms;
    double volts = std::max(0, rawAdcCount - model.reflectedPowerAdcOffset) / 4095.0 * model.referenceVoltageVolts;
    return volts * volts / bridgeOhms;
}

// Applies the single global Watt Meter Trim correction only - deliberately
// NO per-band bandGainDb parameter here, unlike CorrectedForwardPowerWatts.
// The existing _paGainByBandDb table (PA Settings > "PA Gain By Band") was
// empirically characterized against the FORWARD leg only, via a forward-
// power-only "Capture Current Reading" workflow - applying that same
// per-band table to the reverse leg would be an unsourced guess, not a
// real correction, so this stays band-agnostic (trim-only) until/unless
// the reverse leg is independently characterized against real hardware.
inline double CorrectedHl2NativeReflectedPowerWatts(double rawWatts, double trimFactor) {
    return rawWatts * trimFactor;
}

// Shortwave broadcast bands, 2026-08-17 - for the OC Control SWL tab (see
// BuildOcControlTab's own remarks) - standard, internationally published
// ITU broadcast-band edges (same everywhere, not HL2-specific - no
// independent per-project sourcing needed, unlike the ham kBands table
// above). "L/MW" combines longwave (148.5-283.5kHz) and mediumwave
// (526.5-1606.5kHz) into one row - the real gap between them (no broadcast
// allocation) isn't meaningful for this feature's purposes (bandwidth-
// agnostic filter-pin switching, not a precision frequency readout).
extern const std::array<Band, 14> kSwlBands;

// Shortwave broadcast bands in the Band dropdown (2026-10-29, user: add shortwave bands): the combo holds kBands first, then the kSwlBands
// entries after L/MW's neighbours - combo index kBands.size() + i is kSwlBands[i]. Every combo index maps to a Band through this.
[[nodiscard]] const Band* BandForComboIndex(int index);
// VHF/UHF amateur bands (2026-12-22, user: the list of bands needs them): they follow the shortwave entries in the Band dropdown. Only a
// receiver that reaches them (the USB ones) can use them; the buttons are greyed out otherwise. PMR446 (licence-free walkie-talkies) is
// listed with them for listening.
extern const std::array<Band, 5> kVhfBands;
/// Combo index of the first VHF/UHF band; the shortwave bands are the entries from kBands.size() up to here.
[[nodiscard]] int FirstVhfComboIndex();
/// Combo index of the VHF/UHF band containing `hz`, or -1.
[[nodiscard]] int VhfComboIndexForFreq(uint32_t hz);
/// Combo index of the shortwave band containing `hz`, or -1 (L/MW is not offered: it is not shortwave).
[[nodiscard]] int ShortwaveComboIndexForFreq(uint32_t hz);

/// True when the ruler's centre is inside a shortwave broadcast band, the only time the shortwave band plan shows.
[[nodiscard]] bool IsShortwaveBroadcastFrequency(uint32_t hz);

/// The segments a spectrum ruler draws for the visible span: the chosen region's ham band plan, plus the shortwave broadcast
/// bars (amber, labelled with the band name) only while the span's centre is inside a shortwave broadcast band.
[[nodiscard]] std::vector<BandSegment> BandPlanSegmentsForRuler(BandPlanRegion region, double rulerMinHz, double rulerMaxHz);

// OC Control pin count, 2026-08-17 - HL2 register 0x00's real 7-bit
// openCollectorOutputs field (see CommandControlFrame::SetGeneralConfig's
// own remarks) - namespace-scope since both MainWindow and SettingsWindow
// need it.
inline constexpr int kOcPinCount = 7;

// OC Control per-pin TX action, 2026-08-17 - this app's own TX-pin-action
// order: 0=Mox, 1=Tune, 2=TwoTone, 3=Mox+Tune, 4=Mox+TwoTone,
// 5=Tune+TwoTone, 6=Mox+Tune+TwoTone. Namespace-scope
// (not nested in MainWindow) since both MainWindow::UpdateOcExtCtrl and
// SettingsWindow::BuildOcGroupTab need it.
enum class OcTxPinAction : int { Mox, Tune, TwoTone, MoxTune, MoxTwoTone, TuneTwoTone, MoxTuneTwoTone };

// DSP Buffer Size / Filter Size (taps) / Filter Type, 2026-08-23 - grouped
// into 4 mode categories, not per-exact-mode: LSB/USB/DSB/AM/SAM -> Phone,
// FM -> Fm, CWL/CWU -> Cw, DIGU/DIGL/DRM -> Digital. Spec/Wbfm aren't
// handled by any of these categories either (falls through, leaving
// whatever's already active) - mapped here to Phone as the nearest
// equivalent rather than left unhandled. Enum order (SSB/AM, CW, Digital,
// FM) is purely for readability - not load-bearing anywhere.
enum class DspBufferCategory { Phone, Cw, Digital, Fm };
inline constexpr int kDspCategoryCount = 4;

[[nodiscard]] DspBufferCategory GetDspCategory(hl2::wdsp::RxMode mode);
[[nodiscard]] DspBufferCategory GetDspCategory(hl2::wdsp::TxMode mode);

// Buffer Size (samples, WDSP's own internal DSP block size - see
// RxChannel::SetDspBufferSize/TxChannel::SetDspBufferSize's own header
// remarks) - real factory defaults: Phone 64/64 RX/TX, CW 64 RX-only (this
// app has no CW TX buffer control at all - TX reuses whatever's currently
// active when entering CW, since the firmware handles CW timing directly
// and the current DSP buffer size can just carry over), Digital 64/64,
// FM 256/128.
constexpr std::array<int, kDspCategoryCount> kDspBufSizeRxDefaults = {64, 64, 64, 256};
constexpr std::array<int, kDspCategoryCount> kDspBufSizeTxDefaults = {64, 0 /*unused, no CW TX control*/, 64, 128};
constexpr std::array<int, 5> kDspBufSizeOptions = {64, 128, 256, 512, 1024};

// Filter Size (taps, RxChannel::SetBandpassFilterTaps/TxChannel::
// SetFilterTaps) - real factory default: 4096 uniformly across every
// category, RX and TX.
constexpr int kDspFilterSizeDefault = 4096;
constexpr std::array<int, 5> kDspFilterSizeOptions = {1024, 2048, 4096, 8192, 16384};

// Filter Type (RxChannel::SetBandpassFilterLowLatency/TxChannel::
// SetFilterLowLatency) - real factory default: Low Latency (minimum
// phase) uniformly across every category, RX and TX - matches this app's
// own pre-existing connect-time RX push (main_window.cpp's own
// `_rx->SetBandpassFilterLowLatency(true)`).
constexpr bool kDspFilterLowLatencyDefault = true;

} // namespace hl2::gui
