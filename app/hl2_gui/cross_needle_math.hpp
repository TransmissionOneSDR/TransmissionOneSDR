#pragma once

#include <algorithm>
#include <cmath>

/// The arithmetic of a cross-needle power and SWR meter.
namespace hl2::gui {

/// Full scale of the reflected needle is a fifth of the forward needle's (20 W / 4 W, 200 / 40, 2000 / 400).
constexpr double kCrossNeedleReflectedShare = 0.2;

/// The smallest of 20, 200 and 2000 W that holds the power.
inline double CrossNeedleRangeFor(double forwardW) { return forwardW <= 20.0 ? 20.0 : forwardW <= 200.0 ? 200.0 : 2000.0; }

/// How far along its scale a needle sits, 0 - 1. Square-root, as on a real meter: low powers get the room.
inline double CrossNeedleDeflection(double watts, double fullW) {
    return fullW > 0.0 ? std::sqrt(std::clamp(watts / fullW, 0.0, 1.0)) : 0.0;
}

inline double ReflectedFromSwr(double forwardW, double swr) {
    if (std::isinf(swr)) return forwardW;
    const double k = swr > 1.0 ? (swr - 1.0) / (swr + 1.0) : 0.0;
    return forwardW * k * k;
}

/// The reflected needle's share of the forward power on the line for an infinite SWR.
inline double ReflectedAtInfiniteSwr(double forwardW) { return forwardW; }

} // namespace hl2::gui
