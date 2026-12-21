#include <catch2/catch_test_macros.hpp>

#include "hl2/swl/calendar_events.hpp"

using namespace hl2::swl;
using namespace std::chrono;

namespace {
sys_seconds At(int y, unsigned m, unsigned d, int hh, int mm) {
    return sys_days{year{y} / month{m} / day{d}} + hours{hh} + minutes{mm};
}
} // namespace

TEST_CASE("The contest calendar feed is parsed, including the several date styles", "[swl][events]") {
    const char* xml =
        "<rss><channel><title>WA7BNM Contest Calendar</title>\n"
        "<item><title>ARRL EME Contest</title><link>https://x/1</link><description>0000Z, Oct 31 to 2359Z, Nov 1</description></item>\n"
        "<item><title>North American SSB Sprint Contest</title><link>https://x/2</link><description>0000Z-0400Z, Nov 1</description></item>\n"
        "<item><title>Classic Exchange, CW</title><link>https://x/3</link><description>1400Z, Nov 1 to 0800Z, Nov 2 and 1400Z, Mar 3 to 0800Z, Nov 4</description></item>\n"
        "<item><title>Broken</title><description>sometime soon</description></item>\n"
        "<item><title>R&amp;D Sprint</title><description>0100Z-0200Z, Nov 3</description></item>\n"
        "</channel></rss>";
    const auto events = ParseContestRss(xml, At(2026, 10, 31, 12, 0));
    REQUIRE(events.size() == 4);
    CHECK(events[0].title == "ARRL EME Contest");
    CHECK(events[0].start == At(2026, 10, 31, 0, 0));
    CHECK(events[0].end == At(2026, 11, 1, 23, 59));
    CHECK(events[0].category == "Contest");
    CHECK(events[0].url == "https://x/1");
    CHECK(events[1].start == At(2026, 11, 1, 0, 0));
    CHECK(events[1].end == At(2026, 11, 1, 4, 0));
    CHECK(events[2].start == At(2026, 11, 1, 14, 0));   // only the first period is used
    CHECK(events[2].end == At(2026, 11, 2, 8, 0));
    CHECK(events[3].title == "R&D Sprint");
}

TEST_CASE("A contest over New Year picks the right years", "[swl][events]") {
    const char* xml = "<rss><channel><item><title>Stew Perry</title><description>1500Z, Dec 31 to 1500Z, Jan 1</description></item>"
                      "<item><title>Straight Key Night</title><description>0000Z-2359Z, Jan 1</description></item></channel></rss>";
    const auto events = ParseContestRss(xml, At(2026, 12, 30, 12, 0));
    REQUIRE(events.size() == 2);
    CHECK(events[0].start == At(2026, 12, 31, 15, 0));
    CHECK(events[0].end == At(2027, 1, 1, 15, 0));
    CHECK(events[1].start == At(2027, 1, 1, 0, 0));
}

TEST_CASE("A repeating own event moves to its next turn", "[swl][events]") {
    CalendarEvent weekly;
    weekly.title = "Sunday CB net";
    weekly.start = At(2026, 10, 4, 19, 0);   // a Sunday
    weekly.end = At(2026, 10, 4, 20, 0);
    weekly.repeatDays = 7;
    CalendarEvent next;
    REQUIRE(NextOccurrence(weekly, At(2026, 10, 31, 12, 0), next));
    CHECK(next.start == At(2026, 11, 1, 19, 0));
    CHECK(next.end == At(2026, 11, 1, 20, 0));
    REQUIRE(NextOccurrence(weekly, At(2026, 11, 1, 19, 30), next));   // under way: this one
    CHECK(next.start == At(2026, 11, 1, 19, 0));

    CalendarEvent once = weekly;
    once.repeatDays = 0;
    CHECK_FALSE(NextOccurrence(once, At(2026, 10, 31, 12, 0), next));
}

TEST_CASE("Events are due only inside the lead time and not once under way", "[swl][events]") {
    CalendarEvent e;
    e.title = "Test contest";
    e.start = At(2026, 11, 1, 12, 0);
    e.end = At(2026, 11, 1, 18, 0);
    CHECK(DueEvents({e}, At(2026, 11, 1, 11, 29), 30).empty());
    const auto due = DueEvents({e}, At(2026, 11, 1, 11, 30), 30);
    REQUIRE(due.size() == 1);
    CHECK(due[0].minutesUntil == 30);
    CHECK(DueEvents({e}, At(2026, 11, 1, 12, 0), 30).size() == 1);
    CHECK(DueEvents({e}, At(2026, 11, 1, 12, 1), 30).empty());
    CHECK(DueEvents({e}, At(2026, 11, 1, 11, 40), 30)[0].key == DueEvents({e}, At(2026, 11, 1, 11, 50), 30)[0].key);
}
