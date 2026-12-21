#pragma once

#include <utility>

#include <algorithm>
#include <cmath>

// How wide the receiver filter has to be for the digital modes (2026-11-03, user: "i need to have my bandwidth to include the correct hertz for the digital
// services like ft8 etc"). In the digital sideband modes ComputeRxFilterEdges (radio_constants.cpp) puts the passband at 50 Hz up to 50 Hz plus the width, so
// the width has to reach the highest audio frequency the mode uses. The usual 2.7 kHz voice width stops at 2750 Hz and cuts the top off an FT8 band, which runs
// from 200 to 3000 Hz of audio. Pure functions, tested.
namespace hl2::gui {

/// Where the digital passband starts (the same constant ComputeRxFilterEdges uses).
inline constexpr int kDigitalPassbandLowHz = 50;

/// FT8, FT4, WSPR, JT9, JT65, JTTY and FreeDV all sit anywhere in 200 to 3000 Hz of audio, so the passband is 50 to 3050 Hz.
inline constexpr int kWsjtxFamilyWidthHz = 3000;

// FreeDV (2026-12-18): the modem signal sits around 1500 Hz of audio. RADE is about 1.5 kHz wide and FreeDV 1600 about 1.1 kHz;
// each width leaves some 300 Hz either side for a station that is a little off frequency. freeDvMode: 0 = 1600, else RADE.
[[nodiscard]] constexpr int FreeDvFilterWidthHz(int freeDvMode) { return freeDvMode == 0 ? 1700 : 2100; }

/// The audio passband {low, high} for a filter width while FreeDV is on: centred on the signal, not starting at the carrier.
[[nodiscard]] constexpr std::pair<double, double> FreeDvPassbandHz(double widthHz) {
    const double low = 1500.0 - widthHz / 2.0 > 50.0 ? 1500.0 - widthHz / 2.0 : 50.0;
    return {low, low + widthHz};
}

/// SSTV tones run 1100 to 2300 Hz: the passband 50 to 2750 Hz holds them with room to spare and cuts the noise above.
inline constexpr int kSstvFilterWidthHz = 2700;

/// The width (rounded up to 100 Hz, kept between 1000 and 6000 Hz) whose passband reaches `highestAudioHz` plus `marginHz`.
[[nodiscard]] inline int WidthToReachHz(double highestAudioHz, double marginHz = 100.0) {
    const double needed = highestAudioHz + marginHz - kDigitalPassbandLowHz;
    return std::clamp(static_cast<int>(std::ceil(needed / 100.0)) * 100, 1000, 6000);
}

/// RTTY: the higher of the mark and space tones plus the keying sidebands. With "find the tones by itself" on, the pair can be anywhere in the audio.
[[nodiscard]] inline int RttyFilterWidthHz(double markHz, double shiftHz, bool reverse, bool autoTune) {
    if (autoTune) return 3200;
    const double spaceHz = reverse ? markHz - shiftHz : markHz + shiftHz;
    return WidthToReachHz(std::max(markHz, spaceHz));
}

/// PSK31 to PSK500 and QPSK31: the signal reaches about one baud rate above its carrier. With the automatic carrier search (slow modes only) it can be anywhere.
[[nodiscard]] inline int PskFilterWidthHz(double carrierHz, double baud, bool autoCarrier) {
    if (autoCarrier && baud < 70.0) return kWsjtxFamilyWidthHz;
    return WidthToReachHz(carrierHz + baud);
}

} // namespace hl2::gui
