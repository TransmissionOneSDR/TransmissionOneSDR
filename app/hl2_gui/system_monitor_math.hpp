#pragma once

#include <algorithm>
#include <cstdint>

/// The arithmetic behind View > CPU and Network Monitor: two readings of ever-growing counters make one rate.
namespace hl2::gui {

/// Times in Windows' 100 ns units, as GetProcessTimes / GetSystemTimes give them.
struct CpuReading {
    std::uint64_t processBusy = 0;   ///< this program: kernel + user
    std::uint64_t systemIdle = 0;
    std::uint64_t systemTotal = 0;   ///< all processors: kernel (which includes idle) + user
};

struct CpuPercent {
    double app = 0.0;    ///< of the whole PC (all processors = 100), as Task Manager shows it
    double whole = 0.0;  ///< everything running, this program included
};

inline CpuPercent CpuBetween(const CpuReading& before, const CpuReading& now) {
    if (now.systemTotal <= before.systemTotal) return {};
    const double total = static_cast<double>(now.systemTotal - before.systemTotal);
    const double idle = static_cast<double>(now.systemIdle - std::min(now.systemIdle, before.systemIdle));
    const double app = static_cast<double>(now.processBusy - std::min(now.processBusy, before.processBusy));
    return {std::clamp(100.0 * app / total, 0.0, 100.0), std::clamp(100.0 * (total - idle) / total, 0.0, 100.0)};
}

/// Per second. A counter that went backwards (reconnected, adapter removed) reads as nothing rather than a huge spike.
inline double RatePerSecond(std::uint64_t before, std::uint64_t now, double seconds) {
    return now > before && seconds > 0.0 ? static_cast<double>(now - before) / seconds : 0.0;
}

} // namespace hl2::gui
