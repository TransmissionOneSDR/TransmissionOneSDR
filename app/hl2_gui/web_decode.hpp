#pragma once

#include <QString>
#include <algorithm>
#include <cmath>
#include <cstdint>

// The parts of WebSDR decoding with no widgets or network in them, so that they can be tested.
namespace hl2::gui {

enum class WebDecodeMode { Off, Ft8, Ft4, Wspr };

// Sound from a distant receiver arrives late. It is stamped this much earlier than it arrived, and the decoders search a wider
// time window, so delays from about nothing to two seconds or more are all found.
inline constexpr int64_t kWebDecodeDelayMillis = 800;
inline constexpr double kWebDecodeTimeWindowSeconds = 2.0;

// The usual dial frequency (MHz, upper sideband) for this mode on the band the receiver is tuned to; 0 if that band has none.
inline double WebDecodeDialMhz(WebDecodeMode mode, double nowMhz) {
    static constexpr double ft8[] = {1.840, 3.573, 5.357, 7.074, 10.136, 14.074, 18.100, 21.074, 24.915, 28.074, 50.313};
    static constexpr double ft4[] = {3.575, 7.0475, 10.140, 14.080, 18.104, 21.140, 24.919, 28.180, 50.318};
    static constexpr double wspr[] = {0.474200, 1.836600, 3.568600, 5.287200, 7.038600, 10.138700, 14.095600, 18.104600, 21.094600, 24.924600, 28.124600, 50.293000};
    double best = 0.0;
    const auto look = [&](const auto& list) {
        for (double mhz : list) {
            if (std::abs(mhz - nowMhz) < std::max(0.06, nowMhz * 0.04) && (best == 0.0 || std::abs(mhz - nowMhz) < std::abs(best - nowMhz))) best = mhz;
        }
    };
    if (mode == WebDecodeMode::Ft8) look(ft8);
    else if (mode == WebDecodeMode::Ft4) look(ft4);
    else if (mode == WebDecodeMode::Wspr) look(wspr);
    return best;
}

// A decode belongs to the present tuning only if its slot began after the receiver was last retuned.
inline bool WebDecodeSlotIsCurrent(int64_t slotStartMillis, int64_t tunedAtMillis) { return slotStartMillis >= tunedAtMillis - 1500; }

inline QString WebDecodeLine(const QString& clock, const QString& mode, double snrDb, double dialMhz, double toneHz, const QString& message) {
    return QString("%1  %2  %3 dB  %4 MHz  %5")
        .arg(clock, mode)
        .arg(std::lround(snrDb), 3)
        .arg(dialMhz + toneHz / 1e6, 0, 'f', 5)
        .arg(message);
}

} // namespace hl2::gui
