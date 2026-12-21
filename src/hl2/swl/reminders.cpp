#include "hl2/swl/reminders.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace hl2::swl {

namespace {

bool ContainsNoCase(const std::string& haystack, const std::string& needle) {
    if (needle.empty()) return true;
    const auto it = std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end(),
                                [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b)); });
    return it != haystack.end();
}

} // namespace

bool WatchMatches(const EibiEntry& entry, const SwlWatch& watch) {
    if (watch.khz > 0.0 && std::abs(entry.khz - watch.khz) > 0.5) return false;
    return ContainsNoCase(entry.station, watch.text) || ContainsNoCase(entry.language, watch.text) || ContainsNoCase(LanguageName(entry.language), watch.text) ||
           ContainsNoCase(entry.target, watch.text) || ContainsNoCase(entry.country, watch.text);
}

std::vector<SwlDue> DueReminders(const std::vector<EibiEntry>& entries, const std::vector<SwlWatch>& watches, std::chrono::sys_seconds nowUtc) {
    using namespace std::chrono;
    std::vector<SwlDue> due;
    if (watches.empty()) return due;
    const sys_days today = floor<days>(nowUtc);
    const int minuteOfDay = static_cast<int>(duration_cast<minutes>(nowUtc - today).count());
    for (size_t i = 0; i < entries.size(); ++i) {
        const EibiEntry& e = entries[i];
        const int until = (e.startMinute - minuteOfDay + 1440) % 1440;   // 0 = this minute; a start in the past wraps to tomorrow
        for (size_t w = 0; w < watches.size(); ++w) {
            if (until > watches[w].leadMinutes || !WatchMatches(e, watches[w])) continue;
            const sys_days startDay = e.startMinute >= minuteOfDay ? today : today + days{1};
            const year_month_day ymd{startDay};
            const int weekdayMonday0 = (static_cast<int>(weekday{startDay}.c_encoding()) + 6) % 7;   // c_encoding: Sunday = 0
            if (!IsOnAir(e, weekdayMonday0, static_cast<int>(static_cast<unsigned>(ymd.month())), static_cast<int>(static_cast<unsigned>(ymd.day())), e.startMinute)) continue;
            SwlDue d;
            d.entryIndex = i;
            d.watchIndex = w;
            d.minutesUntil = until;
            d.key = std::to_string(static_cast<long long>(e.khz * 10.0)) + "|" + e.station + "|" + std::to_string(e.startMinute) + "|" + std::to_string(startDay.time_since_epoch().count());
            due.push_back(std::move(d));
            break;
        }
    }
    return due;
}

} // namespace hl2::swl
