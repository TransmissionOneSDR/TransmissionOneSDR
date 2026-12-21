#pragma once

#include <optional>

// Fields match the
// bench-confirmed real Juma PA100D status frame exactly (13 colon-
// delimited fields - see JumaLineParser's own remarks). Deliberately
// has NO fault/alarm field: an early belief that a 14th field carried
// an alarm bitmask was bench-disproven on real hardware 2026-07-03 (the
// original JS source this was ported from even removed its own alarm
// UI badges for the same reason - "could never show data").
namespace hl2::hardware {

struct JumaStatus {
    bool Operate = false;
    bool Tx = false;
    int Band = 0; // 0=none, 1=160m ... 9=10m, 10=11m/CB - same scheme as hl2::hardware::FreqHzToBand
    int Gain = 0; // 1-4
    double Swr = 1.0;
    std::optional<double> SupplyVolts;
    std::optional<double> CurrentAmps;
    double ForwardPowerWatts = 0.0;
    std::optional<double> PaTemperatureC;
    int FanSpeed = 0; // 0=off, 1=slow, 2=medium, 3=fast
};

} // namespace hl2::hardware
