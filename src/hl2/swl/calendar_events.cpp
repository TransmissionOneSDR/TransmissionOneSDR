#include "hl2/swl/calendar_events.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace hl2::swl {

namespace {

using namespace std::chrono;

std::string Between(std::string_view text, std::string_view open, std::string_view close) {
    const size_t a = text.find(open);
    if (a == std::string_view::npos) return {};
    const size_t from = a + open.size();
    const size_t b = text.find(close, from);
    if (b == std::string_view::npos) return {};
    return std::string(text.substr(from, b - from));
}

std::string Unescape(std::string s) {
    if (s.rfind("<![CDATA[", 0) == 0 && s.size() >= 12) s = s.substr(9, s.size() - 12);
    const std::pair<const char*, const char*> table[] = {{"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"}, {"&quot;", "\""}, {"&apos;", "'"}, {"&#39;", "'"}};
    for (const auto& [from, to] : table) {
        for (size_t pos = s.find(from); pos != std::string::npos; pos = s.find(from, pos + 1)) s.replace(pos, std::char_traits<char>::length(from), to);
    }
    return s;
}

std::string Trim(std::string s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.pop_back();
    size_t i = 0;
    while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    return s.substr(i);
}

int MonthFromName(std::string_view m) {
    static const char* names[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    if (m.size() < 3) return 0;
    for (int i = 0; i < 12; ++i) {
        if (std::tolower(static_cast<unsigned char>(m[0])) == std::tolower(static_cast<unsigned char>(names[i][0])) &&
            std::tolower(static_cast<unsigned char>(m[1])) == std::tolower(static_cast<unsigned char>(names[i][1])) &&
            std::tolower(static_cast<unsigned char>(m[2])) == std::tolower(static_cast<unsigned char>(names[i][2]))) {
            return i + 1;
        }
    }
    return 0;
}

// "0000Z" -> minutes of the day, advancing `pos`; -1 when it is not a time.
int ReadTime(std::string_view s, size_t& pos) {
    if (pos + 5 > s.size()) return -1;
    for (size_t i = 0; i < 4; ++i) {
        if (!std::isdigit(static_cast<unsigned char>(s[pos + i]))) return -1;
    }
    if (s[pos + 4] != 'Z') return -1;
    const int hh = (s[pos] - '0') * 10 + (s[pos + 1] - '0');
    const int mm = (s[pos + 2] - '0') * 10 + (s[pos + 3] - '0');
    if (hh > 24 || mm > 59) return -1;
    pos += 5;
    return hh * 60 + mm;
}

// "Oct 31" -> month, day, advancing `pos`; false when it is not a date.
bool ReadDate(std::string_view s, size_t& pos, int& month, int& day) {
    while (pos < s.size() && s[pos] == ' ') ++pos;
    if (pos + 3 > s.size()) return false;
    month = MonthFromName(s.substr(pos, 3));
    if (month == 0) return false;
    pos += 3;
    while (pos < s.size() && s[pos] == ' ') ++pos;
    int value = 0, digits = 0;
    while (pos < s.size() && std::isdigit(static_cast<unsigned char>(s[pos])) && digits < 2) {
        value = value * 10 + (s[pos] - '0');
        ++pos;
        ++digits;
    }
    if (digits == 0 || value < 1 || value > 31) return false;
    day = value;
    return true;
}

sys_seconds Moment(int year, int month, int day, int minuteOfDay) {
    const year_month_day ymd{std::chrono::year{year}, std::chrono::month{static_cast<unsigned>(month)}, std::chrono::day{static_cast<unsigned>(day)}};
    if (!ymd.ok()) return sys_seconds{};
    return sys_days{ymd} + minutes{minuteOfDay};
}

// The feed's description: "0000Z, Oct 31 to 2359Z, Nov 1", "0000Z-0400Z, Nov 1", or several of these joined with " and " (the first is used).
bool ParsePeriod(std::string text, int year, sys_seconds& start, sys_seconds& end) {
    const size_t andPos = text.find(" and ");
    if (andPos != std::string::npos) text.resize(andPos);
    size_t pos = 0;
    const int t1 = ReadTime(text, pos);
    if (t1 < 0) return false;
    int m1 = 0, d1 = 0, m2 = 0, d2 = 0, t2 = -1;
    if (pos < text.size() && text[pos] == '-') {   // "0000Z-0400Z, Nov 1": one date
        ++pos;
        t2 = ReadTime(text, pos);
        if (t2 < 0) return false;
        if (pos < text.size() && text[pos] == ',') ++pos;
        if (!ReadDate(text, pos, m1, d1)) return false;
        m2 = m1;
        d2 = d1;
    } else {   // "0000Z, Oct 31 to 2359Z, Nov 1"
        if (pos < text.size() && text[pos] == ',') ++pos;
        if (!ReadDate(text, pos, m1, d1)) return false;
        while (pos < text.size() && text[pos] == ' ') ++pos;
        if (text.compare(pos, 2, "to") != 0) return false;
        pos += 2;
        while (pos < text.size() && text[pos] == ' ') ++pos;
        t2 = ReadTime(text, pos);
        if (t2 < 0) return false;
        if (pos < text.size() && text[pos] == ',') ++pos;
        if (!ReadDate(text, pos, m2, d2)) return false;
    }
    start = Moment(year, m1, d1, t1);
    // The end is in the start's year, or the next one when it falls before the start (a New Year contest).
    end = Moment(year, m2, d2, t2);
    if (start == sys_seconds{} || end == sys_seconds{}) return false;
    if (end < start) end = Moment(year + 1, m2, d2, t2);
    if (end == sys_seconds{}) return false;
    return true;
}

} // namespace

std::vector<CalendarEvent> ParseContestRss(std::string_view xml, sys_seconds now) {
    std::vector<CalendarEvent> events;
    const year_month_day today{floor<days>(now)};
    const int year = static_cast<int>(today.year());
    size_t cursor = 0;
    while (true) {
        const size_t a = xml.find("<item>", cursor);
        if (a == std::string_view::npos) break;
        const size_t b = xml.find("</item>", a);
        if (b == std::string_view::npos) break;
        const std::string_view item = xml.substr(a, b - a);
        cursor = b + 7;
        CalendarEvent e;
        e.title = Trim(Unescape(Between(item, "<title>", "</title>")));
        e.url = Trim(Unescape(Between(item, "<link>", "</link>")));
        e.category = "Contest";
        if (e.title.empty()) continue;
        sys_seconds start{}, end{};
        const std::string description = Trim(Unescape(Between(item, "<description>", "</description>")));
        // The feed gives no year: take the one that puts the start closest to now (December's feed lists January contests, and the reverse).
        bool ok = false;
        for (int y : {year, year - 1, year + 1}) {
            sys_seconds s{}, en{};
            if (!ParsePeriod(description, y, s, en)) continue;
            if (!ok || std::abs(duration_cast<hours>(s - now).count()) < std::abs(duration_cast<hours>(start - now).count())) {
                start = s;
                end = en;
                ok = true;
            }
        }
        if (!ok) continue;
        e.start = start;
        e.end = end;
        events.push_back(std::move(e));
    }
    return events;
}

bool NextOccurrence(const CalendarEvent& event, sys_seconds now, CalendarEvent& next) {
    next = event;
    if (event.end > now) return true;
    if (event.repeatDays <= 0) return false;
    const auto step = days{event.repeatDays};
    const auto length = event.end - event.start;
    // The first repeat that has not ended yet.
    const auto behind = floor<days>(now - event.end);
    const long long repeats = static_cast<long long>(behind / step) + 1;
    next.start = event.start + step * repeats;
    next.end = next.start + length;
    while (next.end <= now) {
        next.start += step;
        next.end += step;
    }
    return true;
}

std::vector<DueEvent> DueEvents(const std::vector<CalendarEvent>& events, sys_seconds now, int leadMinutes) {
    std::vector<DueEvent> due;
    for (const CalendarEvent& event : events) {
        CalendarEvent next;
        if (!NextOccurrence(event, now, next)) continue;
        if (next.start < now) continue;   // already under way
        const auto until = duration_cast<minutes>(next.start - now);
        if (until.count() > leadMinutes) continue;
        DueEvent d;
        d.event = next;
        d.minutesUntil = static_cast<int>(until.count());
        d.key = next.title + "|" + std::to_string(next.start.time_since_epoch().count());
        due.push_back(std::move(d));
    }
    return due;
}

} // namespace hl2::swl
