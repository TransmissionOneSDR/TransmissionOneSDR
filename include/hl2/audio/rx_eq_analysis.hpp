#pragma once

#include <span>
#include <vector>

// RX EQ Wizard - 2026-09-27, user: modeled on home-cinema AV receiver
// "room correction" wizards (Audyssey/YPAO/Dirac Live) - "my home cinema
// receiver setup... with a microphone connected and it analysis it."
// Genuinely different problem from the TX Mic Wizard (tx_mic_analysis.hpp):
// that one corrects the operator's OWN VOICE going out; this one corrects
// what the OPERATOR HEARS coming in - the headphones/speakers/room's own
// frequency response, not the radio's own audio. Same "pure, GUI-
// independent math" convention as every other tx_*/rx_* module in this
// directory - the app_hl2_gui layer owns the real WASAPI playback+capture
// wiring and the per-band sequencing; nothing here touches a live radio,
// QSettings, or any real audio device.
//
// Design chosen 2026-09-27 (user's own picks, after this module's own
// research pass): per-band tone bursts (not a full log-sweep + FIR
// deconvolution - a fundamentally more accurate but much more involved
// approach real room-correction tools also offer, deferred as future
// work), a flat target curve (not a "house curve" tilt - also a real,
// deliberate choice among what real room-correction tools do), RX1's own
// Graphic EQ only (not RX2, not a post-diversity-combine measurement).
//
// Because only ONE frequency plays at a time (unlike TX Mic Wizard's
// single simultaneous-multi-band recording, analyzed after the fact via a
// bank of bandpass filters), isolation here comes from TIME, not
// FILTERING - the caller plays one band's tone, captures the mic
// response during that same window, and moves on. This module therefore
// only ever needs a plain RMS level per band, not a per-band bandpass
// scan - a genuinely simpler measurement than tx_mic_analysis.hpp's own.
namespace hl2::audio {

// A single band's test tone, ready to Enqueue into a WasapiPlayer. Fixed,
// conservative amplitude (not derived from anything - there is no
// existing "speaker/headphone calibration tone" reference in this app to
// match, same "first-cut, named constant" posture as tx_mic_analysis.hpp's
// own kTargetPeakDbfs) - loud enough to measure well above any room noise
// floor through a real mic, quiet enough to never risk a startled
// operator or a driven speaker.
[[nodiscard]] std::vector<float> GenerateRxEqCalibrationTone(double frequencyHz, double sampleRateHz, size_t sampleCount);

// Plain RMS level (dB, NOT calibrated to dBFS - same "only relative
// comparisons between bands are meaningful" caveat as
// tx_mic_analysis.hpp's own AnalyzeMicSamples) of samples captured while
// ONE band's tone was playing. skipSamples trims a settle window from the
// FRONT before measuring - the tone's own attack transient and any room
// reflections still ringing from whatever played immediately before
// (the previous band's own tone, or silence) would otherwise bias a short
// window's RMS. Returns -100.0 (this module's own real "silence/no
// signal" floor, matching tx_mic_analysis.hpp's own convention) if
// skipSamples consumes the whole buffer.
[[nodiscard]] double MeasureRxEqBandRmsDb(std::span<const float> samples, size_t skipSamples);

// Suggests absolute RX Graphic EQ band gains (dB) that flatten the
// measured response toward its own across-band average - same technique
// tx_mic_analysis.hpp's own ComputeSuggestedTxSettings/
// ComputeFullChainSuggestedTxSettings already use for TX EQ (partial
// correction toward the mean, capped per-band delta, clamped to the real
// spinbox range), applied here to a flat target curve (the user's own
// choice, 2026-09-27 - see this file's own top remarks). measuredRmsDb
// and currentGainsDb must be the same length (this app's real RX EQ is a
// FIXED 10-band ISO ladder, see wdsp_channel.hpp's own SetRxEqGains
// remarks) - a mismatch returns currentGainsDb unchanged, same "never
// guess" posture as every other suggestion module in this app.
[[nodiscard]] std::vector<double> ComputeRxEqCorrection(const std::vector<double>& measuredRmsDb,
                                                         const std::vector<double>& currentGainsDb);

} // namespace hl2::audio
