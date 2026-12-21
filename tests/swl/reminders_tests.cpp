#include <catch2/catch_test_macros.hpp>

#include "hl2/swl/reminders.hpp"

using namespace hl2::swl;
using namespace std::chrono;

namespace {
EibiEntry Entry(double khz, int startMinute, int endMinute, const char* station, const char* language = "E", uint8_t days = 0x7F) {
    EibiEntry e;
    e.khz = khz;
    e.startMinute = startMinute;
    e.endMinute = endMinute;
    e.station = station;
    e.language = language;
    e.target = "NAm";
    e.country = "CHN";
    e.dayMask = days;
    return e;
}
sys_seconds At(int y, unsigned m, unsigned d, int hh, int mm) {
    return sys_days{year{y} / month{m} / day{d}} + hours{hh} + minutes{mm};
}
} // namespace

TEST_CASE("A watch matches station, language name, target or country, and can be narrowed to a frequency", "[swl]") {
    const EibiEntry e = Entry(5850, 900, 960, "China Radio Intl");
    CHECK(WatchMatches(e, {"china", 0.0, 5}));
    CHECK(WatchMatches(e, {"english", 0.0, 5}));
    CHECK(WatchMatches(e, {"NAm", 0.0, 5}));
    CHECK(WatchMatches(e, {"CHN", 0.0, 5}));
    CHECK_FALSE(WatchMatches(e, {"BBC", 0.0, 5}));
    CHECK(WatchMatches(e, {"china", 5850.0, 5}));
    CHECK_FALSE(WatchMatches(e, {"china", 6000.0, 5}));
}

TEST_CASE("A reminder is due only inside its lead time before the start", "[swl]") {
    const std::vector<EibiEntry> entries{Entry(5850, 15 * 60, 16 * 60, "China Radio Intl")};
    const std::vector<SwlWatch> watches{{"china", 0.0, 5}};
    CHECK(DueReminders(entries, watches, At(2026, 10, 31, 14, 54)).empty());          // 6 minutes before: too early
    REQUIRE(DueReminders(entries, watches, At(2026, 10, 31, 14, 55)).size() == 1);    // 5 minutes before
    CHECK(DueReminders(entries, watches, At(2026, 10, 31, 14, 55))[0].minutesUntil == 5);
    REQUIRE(DueReminders(entries, watches, At(2026, 10, 31, 15, 0)).size() == 1);     // the minute it starts
    CHECK(DueReminders(entries, watches, At(2026, 10, 31, 15, 1)).empty());           // already under way
    CHECK(DueReminders(entries, {}, At(2026, 10, 31, 14, 55)).empty());               // no watches
}

TEST_CASE("The same broadcast has the same key on one date and a different one the next day", "[swl]") {
    const std::vector<EibiEntry> entries{Entry(5850, 15 * 60, 16 * 60, "China Radio Intl")};
    const std::vector<SwlWatch> watches{{"china", 0.0, 5}};
    const auto a = DueReminders(entries, watches, At(2026, 10, 31, 14, 56));
    const auto b = DueReminders(entries, watches, At(2026, 10, 31, 14, 58));
    const auto c = DueReminders(entries, watches, At(2026, 11, 1, 14, 58));
    REQUIRE((a.size() == 1 && b.size() == 1 && c.size() == 1));
    CHECK(a[0].key == b[0].key);
    CHECK(a[0].key != c[0].key);
}

TEST_CASE("A start just after midnight is found from the evening before and uses the new day's schedule", "[swl]") {
    // 2026-10-31 is a Saturday; the broadcast runs Sundays only, starting 00:02.
    const std::vector<EibiEntry> entries{Entry(9570, 2, 62, "Sunday Service", "E", 0x40)};
    const std::vector<SwlWatch> watches{{"sunday", 0.0, 5}};
    CHECK(DueReminders(entries, watches, At(2026, 10, 31, 23, 58)).size() == 1);   // Saturday 23:58 -> Sunday 00:02
    CHECK(DueReminders(entries, watches, At(2026, 11, 1, 23, 58)).empty());       // Sunday 23:58 -> Monday 00:02: not on Mondays
}

TEST_CASE("A broadcast that is not scheduled for that day gives no reminder", "[swl]") {
    // Monday to Friday only; 2026-10-31 is a Saturday.
    const std::vector<EibiEntry> entries{Entry(5850, 15 * 60, 16 * 60, "Weekday News", "E", 0x1F)};
    CHECK(DueReminders(entries, {{"weekday", 0.0, 5}}, At(2026, 10, 31, 14, 57)).empty());
    CHECK(DueReminders(entries, {{"weekday", 0.0, 5}}, At(2026, 11, 2, 14, 57)).size() == 1);   // Monday
}
