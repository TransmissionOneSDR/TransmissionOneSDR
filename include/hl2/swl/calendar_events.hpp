#pragma once

#include <chrono>
#include <string>
#include <string_view>
#include <vector>

namespace hl2::swl {

/// A dated event the operator can be reminded about (user, 2026-10-31): a ham contest from the WA7BNM calendar, or one the operator added
/// (a special-event station, a CB competition, a net...).
struct CalendarEvent {
    std::string title;
    std::string category;   ///< "Contest", "Special event", "CB" or "Other"
    std::chrono::sys_seconds start{};
    std::chrono::sys_seconds end{};
    std::string url;
    int repeatDays = 0;     ///< own events only: 0 = once, 7 = every week, 1 = every day
    int receiver = 1;       // scheduled recordings only: which receiver is tuned and recorded (1 or 2)
    double freqKhz = 0.0;   // scheduled recordings only: tune RX1 here when it starts (0 = leave the radio where it is)
    std::string mode;       // scheduled recordings only: receive mode to set with the frequency (empty = leave it)
};

/// Parses the WA7BNM contest calendar RSS (https://www.contestcalendar.com/calendar.rss). `now` supplies the year: the feed's dates carry none.
/// Items whose dates cannot be read are skipped. Where an item lists several periods, the first is used.
[[nodiscard]] std::vector<CalendarEvent> ParseContestRss(std::string_view xml, std::chrono::sys_seconds now);

/// The next time `event` happens that has not yet ended at `now`: itself when it is once-only (or has not ended), else the next repeat.
/// Returns false when it has finished for good.
[[nodiscard]] bool NextOccurrence(const CalendarEvent& event, std::chrono::sys_seconds now, CalendarEvent& next);

/// Events that start within `leadMinutes` after `now` (an event already under way is not listed); each carries a key unique to that
/// event and start time, so the caller can raise it once.
struct DueEvent {
    CalendarEvent event;
    int minutesUntil = 0;
    std::string key;
};
[[nodiscard]] std::vector<DueEvent> DueEvents(const std::vector<CalendarEvent>& events, std::chrono::sys_seconds now, int leadMinutes);

} // namespace hl2::swl
