#pragma once

#include <chrono>
#include <string>
#include <vector>

#include "hl2/swl/eibi.hpp"

namespace hl2::swl {

/// A shortwave broadcast the operator wants a reminder about (user, 2026-10-31). `text` is matched the way the Shortwave list's filter is: a
/// case-insensitive part of the station, language (code or name), target area or country. `khz` > 0 narrows it to that frequency.
struct SwlWatch {
    std::string text;
    double khz = 0.0;
    int leadMinutes = 5;   ///< how long before the broadcast starts the reminder is due
    int receiver = 1;      ///< which receiver a click on the reminder tunes (1 or 2)
};

/// A reminder that is due now: the broadcast `entry` (index into the schedule) starts in `minutesUntil` minutes.
struct SwlDue {
    size_t entryIndex = 0;
    size_t watchIndex = 0;
    int minutesUntil = 0;
    std::string key;   ///< stable for this broadcast on this date, so the caller can raise each reminder once
};

[[nodiscard]] bool WatchMatches(const EibiEntry& entry, const SwlWatch& watch);

/// The broadcasts that start within their watch's lead time of `nowUtc` (a broadcast already under way is not listed). Each broadcast is
/// listed once, for the first watch that matches it.
[[nodiscard]] std::vector<SwlDue> DueReminders(const std::vector<EibiEntry>& entries, const std::vector<SwlWatch>& watches,
                                               std::chrono::sys_seconds nowUtc);

} // namespace hl2::swl
