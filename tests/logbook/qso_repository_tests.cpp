#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <random>
#include <sstream>

#include "hl2/logbook/qso_repository.hpp"

using namespace hl2::logbook;

namespace {

// SAFETY: every test in this file constructs QsoRepository with an
// explicit directoryOverride pointing at a fresh, uniquely-named
// subdirectory of the OS temp dir - NEVER the real
// %LOCALAPPDATA%\HL2Controller\*.sqlite3 files, which hold the operator's
// irreplaceable QSOs. RAII-deletes its own temp
// directory on destruction so repeated test runs don't accumulate junk.
class TempLogbookDir {
public:
    TempLogbookDir() {
        std::random_device rd;
        std::ostringstream name;
        name << "hl2_logbook_test_" << std::chrono::steady_clock::now().time_since_epoch().count() << "_" << rd();
        _path = std::filesystem::temp_directory_path() / name.str();
        std::filesystem::create_directories(_path);
    }
    ~TempLogbookDir() {
        std::error_code ec;
        std::filesystem::remove_all(_path, ec);
    }
    TempLogbookDir(const TempLogbookDir&) = delete;
    TempLogbookDir& operator=(const TempLogbookDir&) = delete;

    [[nodiscard]] const std::filesystem::path& path() const { return _path; }

private:
    std::filesystem::path _path;
};

Qso MakeQso(const std::string& call, const std::string& band, const std::string& qsoDate = "20260813", const std::string& timeOn = "120000") {
    Qso q;
    q.call = call;
    q.qsoDate = qsoDate;
    q.timeOn = timeOn;
    q.band = band;
    q.mode = "USB";
    q.rstSent = "59";
    q.rstRcvd = "59";
    return q;
}

} // namespace

TEST_CASE("QsoRepository never touches the real HL2Controller directory", "[logbook]") {
    TempLogbookDir dir;
    QsoRepository repo(dir.path());
    // DbPath must resolve under our own temp dir, not DefaultLogbookDirectory().
    REQUIRE(repo.DbPath("ham").parent_path() == dir.path());
    REQUIRE(repo.DbPath("11m").parent_path() == dir.path());
    REQUIRE(repo.DbPath("ham") != DefaultLogbookDirectory() / "logbook_ham.sqlite3");
}

TEST_CASE("QsoRepository::LogKeyForBand routes 11M to 11m, everything else to ham", "[logbook]") {
    REQUIRE(QsoRepository::LogKeyForBand("11M") == "11m");
    REQUIRE(QsoRepository::LogKeyForBand("11m") == "11m"); // case-insensitive, ordinal (byte-for-byte) comparison
    REQUIRE(QsoRepository::LogKeyForBand("20M") == "ham");
    REQUIRE(QsoRepository::LogKeyForBand(std::nullopt) == "ham");
    REQUIRE(QsoRepository::LogKeyForBand("40M") == "ham");
}

TEST_CASE("QsoRepository basic insert/list/get/delete CRUD", "[logbook]") {
    TempLogbookDir dir;
    QsoRepository repo(dir.path());

    Qso q = MakeQso("G0ABC", "20M");
    q.name = "Alice";
    q.comment = "Nice signal";
    int64_t id = repo.InsertQso("ham", q);
    REQUIRE(id > 0);

    auto fetched = repo.GetQsoById("ham", id);
    REQUIRE(fetched.has_value());
    REQUIRE(fetched->call == "G0ABC"); // uppercased on insert
    REQUIRE(fetched->name == "Alice");
    REQUIRE(fetched->comment == "Nice signal");
    REQUIRE(fetched->qslSent == "N");
    REQUIRE(fetched->qslRcvd == "N");

    auto listed = repo.ListQso("ham");
    REQUIRE(listed.size() == 1);
    REQUIRE(listed[0].call == "G0ABC");

    repo.DeleteQso("ham", id);
    REQUIRE_FALSE(repo.GetQsoById("ham", id).has_value());
    REQUIRE(repo.ListQso("ham").empty());
}

TEST_CASE("QsoRepository routes by band into independent ham/11m databases", "[logbook]") {
    TempLogbookDir dir;
    QsoRepository repo(dir.path());

    int64_t hamId = repo.InsertQso("ham", MakeQso("M0XYZ", "20M"));
    int64_t elevenId = repo.InsertQso("11m", MakeQso("14SD120", "11M"));

    REQUIRE(repo.ListQso("ham").size() == 1);
    REQUIRE(repo.ListQso("11m").size() == 1);
    // Each database has its own independent autoincrement sequence, so
    // hamId/elevenId can coincidentally be the same integer (both "1" for
    // the first row in an empty db) - that's expected, NOT a collision,
    // since (logKey, id) together identify a row, not id alone. Prove
    // real separation by content instead of assuming a numeric mismatch.
    REQUIRE(repo.GetQsoById("ham", hamId)->call == "M0XYZ");
    REQUIRE(repo.GetQsoById("11m", elevenId)->call == "14SD120");
    REQUIRE(repo.ListQso("ham")[0].call == "M0XYZ");
    REQUIRE(repo.ListQso("11m")[0].call == "14SD120");
}

TEST_CASE("QsoRepository::UpdateQso updates in place when band stays in the same log", "[logbook]") {
    TempLogbookDir dir;
    QsoRepository repo(dir.path());

    int64_t id = repo.InsertQso("ham", MakeQso("G0ABC", "20M"));
    Qso edited = MakeQso("G0ABC", "40M"); // still "ham" (not 11M), stays in place
    edited.name = "Updated";
    auto result = repo.UpdateQso("ham", id, edited);

    REQUIRE_FALSE(result.moved);
    auto fetched = repo.GetQsoById("ham", id);
    REQUIRE(fetched.has_value());
    REQUIRE(fetched->band == "40M");
    REQUIRE(fetched->name == "Updated");
}

TEST_CASE("QsoRepository::UpdateQso moves the row across databases when the new band crosses the 11M boundary", "[logbook]") {
    TempLogbookDir dir;
    QsoRepository repo(dir.path());

    int64_t id = repo.InsertQso("ham", MakeQso("G0ABC", "20M"));
    Qso edited = MakeQso("G0ABC", "11M"); // now crosses into the 11m log
    auto result = repo.UpdateQso("ham", id, edited);

    REQUIRE(result.moved);
    REQUIRE(result.newLogKey == "11m");
    REQUIRE(result.newId.has_value());
    // NOT asserting *result.newId != id - the destination "11m" database
    // has its own independent autoincrement sequence, so the new id can
    // coincidentally equal the old one (both "1" when both dbs start
    // empty) without indicating anything went wrong - see this file's own
    // "routes by band" test for the same reasoning.

    // Gone from the old database...
    REQUIRE_FALSE(repo.GetQsoById("ham", id).has_value());
    // ...present in the new one under its new id.
    auto moved = repo.GetQsoById("11m", *result.newId);
    REQUIRE(moved.has_value());
    REQUIRE(moved->band == "11M");
    REQUIRE(moved->call == "G0ABC");
}

namespace {
// Matches QsoRepository's own private TodayUtcYyyymmdd exactly (UTC
// YYYYMMDD) - tests need this to construct a QSO that CheckDuplicateToday
// will actually recognize as "today", since hardcoding a date would break
// the moment this test suite is run on a different day.
std::string TodayUtcYyyymmdd() {
    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tmUtc{};
#ifdef _WIN32
    gmtime_s(&tmUtc, &t);
#else
    gmtime_r(&t, &tmUtc);
#endif
    char buf[16];
    std::strftime(buf, sizeof(buf), "%Y%m%d", &tmUtc);
    return std::string(buf);
}
} // namespace

TEST_CASE("QsoRepository::CheckDuplicateToday finds a same-call-band-mode QSO logged today", "[logbook]") {
    TempLogbookDir dir;
    QsoRepository repo(dir.path());

    auto dup = repo.CheckDuplicateToday("ham", "G0ABC", "20M", "USB", std::nullopt);
    REQUIRE_FALSE(dup.has_value()); // nothing logged yet

    Qso q = MakeQso("G0ABC", "20M", TodayUtcYyyymmdd());
    repo.InsertQso("ham", q);

    auto found = repo.CheckDuplicateToday("ham", "g0abc", "20M", "USB", std::nullopt); // lowercase input, matches case-insensitively (uppercased internally)
    REQUIRE(found.has_value());

    // excludeId skips the QSO's own id (editing shouldn't flag itself).
    auto excluded = repo.CheckDuplicateToday("ham", "G0ABC", "20M", "USB", found->id);
    REQUIRE_FALSE(excluded.has_value());

    // Different mode -> not a duplicate.
    auto differentMode = repo.CheckDuplicateToday("ham", "G0ABC", "20M", "CW", std::nullopt);
    REQUIRE_FALSE(differentMode.has_value());
}

TEST_CASE("QsoRepository::WorkedBefore counts entity-level prior contacts on a band", "[logbook]") {
    TempLogbookDir dir;
    QsoRepository repo(dir.path());

    auto none = repo.WorkedBefore("ham", "England", "20M");
    REQUIRE_FALSE(none.worked);
    REQUIRE(none.count == 0);

    Qso q1 = MakeQso("G0ABC", "20M");
    q1.dxccName = "England";
    repo.InsertQso("ham", q1);
    Qso q2 = MakeQso("M0XYZ", "20M");
    q2.dxccName = "England";
    repo.InsertQso("ham", q2);

    auto worked = repo.WorkedBefore("ham", "England", "20M");
    REQUIRE(worked.worked);
    REQUIRE(worked.count == 2);
    REQUIRE(worked.firstDate.has_value());

    // Different band -> not counted (band-scoped, per-award).
    auto otherBand = repo.WorkedBefore("ham", "England", "40M");
    REQUIRE_FALSE(otherBand.worked);
}

TEST_CASE("QsoRepository::ListQso free-text search filters by call or dxcc_name", "[logbook]") {
    TempLogbookDir dir;
    QsoRepository repo(dir.path());

    Qso q1 = MakeQso("G0ABC", "20M");
    q1.dxccName = "England";
    repo.InsertQso("ham", q1);
    Qso q2 = MakeQso("JA1XYZ", "20M");
    q2.dxccName = "Japan";
    repo.InsertQso("ham", q2);

    REQUIRE(repo.ListQso("ham", "G0").size() == 1);
    REQUIRE(repo.ListQso("ham", "japan").size() == 1); // case-insensitive, matches dxcc_name
    REQUIRE(repo.ListQso("ham", "nomatch").empty());
    REQUIRE(repo.ListQso("ham").size() == 2); // empty search lists everything
}

TEST_CASE("QsoRepository::Stats reports total/entities/byBand", "[logbook]") {
    TempLogbookDir dir;
    QsoRepository repo(dir.path());

    Qso q1 = MakeQso("G0ABC", "20M");
    q1.dxccName = "England";
    repo.InsertQso("ham", q1);
    Qso q2 = MakeQso("DL1XYZ", "40M");
    q2.dxccName = "Germany";
    repo.InsertQso("ham", q2);
    Qso q3 = MakeQso("M0ABC", "20M");
    q3.dxccName = "England";
    repo.InsertQso("ham", q3);

    auto stats = repo.Stats("ham");
    REQUIRE(stats.total == 3);
    REQUIRE(stats.entities == 2); // distinct dxcc_name: England, Germany
    REQUIRE(stats.byBand.size() == 2);
}

TEST_CASE("QsoRepository::WorkedEntities is 11m-log-scoped AND band='11M'-filtered", "[logbook]") {
    TempLogbookDir dir;
    QsoRepository repo(dir.path());

    Qso q1 = MakeQso("14SD120", "11M");
    q1.dxccName = "France";
    repo.InsertQso("11m", q1);
    Qso q2 = MakeQso("26AB001", "11M");
    q2.dxccName = "England";
    repo.InsertQso("11m", q2);
    // A duplicate entity should not appear twice (DISTINCT).
    Qso q3 = MakeQso("14SD121", "11M");
    q3.dxccName = "France";
    repo.InsertQso("11m", q3);
    // Deliberately mis-filed row (band != 11M, e.g. from manual DB
    // editing) - the extra "band = '11M'" filter in the real query must
    // exclude this even though it lives in the 11m database.
    Qso q4 = MakeQso("G0ABC", "20M");
    q4.dxccName = "England";
    repo.InsertQso("11m", q4);

    auto worked = repo.WorkedEntities();
    REQUIRE(worked.size() == 2);
    REQUIRE(std::find(worked.begin(), worked.end(), "France") != worked.end());
    REQUIRE(std::find(worked.begin(), worked.end(), "England") != worked.end());
}

TEST_CASE("QsoRepository::WorkedHamEntities is ham-log-scoped with no band filter", "[logbook]") {
    TempLogbookDir dir;
    QsoRepository repo(dir.path());

    Qso q1 = MakeQso("G0ABC", "20M");
    q1.dxccName = "England";
    repo.InsertQso("ham", q1);
    Qso q2 = MakeQso("DL1XYZ", "40M");
    q2.dxccName = "Germany";
    repo.InsertQso("ham", q2);
    // Same entity worked on a different band - still just one entry (DISTINCT).
    Qso q3 = MakeQso("M0XYZ", "80M");
    q3.dxccName = "England";
    repo.InsertQso("ham", q3);
    // "11m"-log row must not leak into WorkedHamEntities.
    Qso q4 = MakeQso("14SD120", "11M");
    q4.dxccName = "France";
    repo.InsertQso("11m", q4);

    auto worked = repo.WorkedHamEntities();
    REQUIRE(worked.size() == 2);
    REQUIRE(std::find(worked.begin(), worked.end(), "England") != worked.end());
    REQUIRE(std::find(worked.begin(), worked.end(), "Germany") != worked.end());
    REQUIRE(std::find(worked.begin(), worked.end(), "France") == worked.end());
}

TEST_CASE("QsoRepository::StatsDetailed reports byMode/byHour/topEntities/todayCount/qslCounts", "[logbook]") {
    TempLogbookDir dir;
    QsoRepository repo(dir.path());
    std::string today = TodayUtcYyyymmdd();

    Qso q1 = MakeQso("G0ABC", "20M", today, "090000");
    q1.mode = "USB";
    q1.dxccName = "England";
    q1.qslSent = "Y";
    q1.qslRcvd = "N";
    repo.InsertQso("ham", q1);

    Qso q2 = MakeQso("DL1XYZ", "40M", today, "091500");
    q2.mode = "CW";
    q2.dxccName = "Germany";
    q2.qslSent = "Y";
    q2.qslRcvd = "Y";
    repo.InsertQso("ham", q2);

    Qso q3 = MakeQso("M0DEF", "20M", "20200101", "150000"); // NOT today
    q3.mode = "USB";
    q3.dxccName = "England";
    q3.qslSent = "N";
    q3.qslRcvd = "N";
    repo.InsertQso("ham", q3);

    auto d = repo.StatsDetailed("ham");

    REQUIRE(d.basic.total == 3);
    REQUIRE(d.basic.entities == 2);

    // byMode: USB=2, CW=1, ordered by count desc.
    REQUIRE(d.byMode.size() == 2);
    REQUIRE(d.byMode[0].mode == "USB");
    REQUIRE(d.byMode[0].count == 2);
    REQUIRE(d.byMode[1].mode == "CW");
    REQUIRE(d.byMode[1].count == 1);

    // byHour: substr(time_on,1,2) -> "09" (x2), "15" (x1), ordered by hour text asc.
    REQUIRE(d.byHour.size() == 2);
    REQUIRE(d.byHour[0].hour == "09");
    REQUIRE(d.byHour[0].count == 2);
    REQUIRE(d.byHour[1].hour == "15");
    REQUIRE(d.byHour[1].count == 1);

    // topEntities: England=2, Germany=1.
    REQUIRE(d.topEntities.size() == 2);
    REQUIRE(d.topEntities[0].dxccName == "England");
    REQUIRE(d.topEntities[0].count == 2);
    REQUIRE(d.topEntities[1].dxccName == "Germany");
    REQUIRE(d.topEntities[1].count == 1);

    REQUIRE(d.todayCount == 2); // q1 + q2, not q3
    REQUIRE(d.qslSentCount == 2); // q1 + q2
    REQUIRE(d.qslRcvdCount == 1); // q2 only
}

// --- 2026-09-28 feature-audit additions: gridSquare/qslVia fields, ---
// --- ConfirmedEntities, FindDuplicates, QsosByDate                  ---

TEST_CASE("QsoRepository round-trips gridSquare/qslSentVia/qslRcvdVia through insert and get", "[logbook]") {
    TempLogbookDir dir;
    QsoRepository repo(dir.path());

    Qso q = MakeQso("G0ABC", "20M");
    q.gridSquare = "IO91wm";
    q.qslSent = "Y";
    q.qslSentVia = "LoTW";
    q.qslRcvd = "Y";
    q.qslRcvdVia = "Paper";
    int64_t id = repo.InsertQso("ham", q);

    auto fetched = repo.GetQsoById("ham", id);
    REQUIRE(fetched.has_value());
    REQUIRE(fetched->gridSquare == "IO91wm");
    REQUIRE(fetched->qslSentVia == "LoTW");
    REQUIRE(fetched->qslRcvdVia == "Paper");

    // A QSO that never sets these leaves them unset (nullopt), not an
    // empty string - the explicit-column-list ReadQsoRow (replacing the
    // old SELECT *, see qso_repository.cpp's own remarks) must still
    // report NULL correctly for a field nobody ever wrote.
    Qso plain = MakeQso("M0DEF", "40M");
    int64_t plainId = repo.InsertQso("ham", plain);
    auto fetchedPlain = repo.GetQsoById("ham", plainId);
    REQUIRE(fetchedPlain.has_value());
    REQUIRE_FALSE(fetchedPlain->gridSquare.has_value());
    REQUIRE_FALSE(fetchedPlain->qslSentVia.has_value());
    REQUIRE_FALSE(fetchedPlain->qslRcvdVia.has_value());
}

TEST_CASE("QsoRepository::ConfirmedEntities/ConfirmedHamEntities only count qsl_rcvd='Y'", "[logbook]") {
    TempLogbookDir dir;
    QsoRepository repo(dir.path());

    Qso worked = MakeQso("G0ABC", "20M");
    worked.dxccName = "England";
    worked.qslRcvd = "N";
    repo.InsertQso("ham", worked);

    Qso confirmed = MakeQso("DL1XYZ", "40M");
    confirmed.dxccName = "Germany";
    confirmed.qslRcvd = "Y";
    repo.InsertQso("ham", confirmed);

    auto workedEntities = repo.WorkedHamEntities();
    auto confirmedEntities = repo.ConfirmedHamEntities();
    REQUIRE(workedEntities.size() == 2); // both England and Germany were WORKED
    REQUIRE(confirmedEntities.size() == 1); // only Germany is CONFIRMED
    REQUIRE(confirmedEntities.front() == "Germany");
}

TEST_CASE("QsoRepository::FindDuplicates groups same call+band+mode regardless of date", "[logbook]") {
    TempLogbookDir dir;
    QsoRepository repo(dir.path());

    // Two G0ABC/20M/USB contacts, different dates - a real duplicate this
    // feature exists to catch (CheckDuplicateToday alone would miss it,
    // being same-UTC-day-only).
    repo.InsertQso("ham", MakeQso("G0ABC", "20M", "20260101", "090000"));
    repo.InsertQso("ham", MakeQso("G0ABC", "20M", "20260815", "100000"));
    // A third G0ABC contact on a DIFFERENT band/mode - NOT part of the
    // same duplicate group (call+band+mode must all match).
    Qso differentMode = MakeQso("G0ABC", "20M", "20260301", "110000");
    differentMode.mode = "CW";
    repo.InsertQso("ham", differentMode);
    // A genuinely unique call - must not appear in the report at all.
    repo.InsertQso("ham", MakeQso("M0DEF", "40M", "20260101", "120000"));

    auto groups = repo.FindDuplicates("ham");
    REQUIRE(groups.size() == 1);
    REQUIRE(groups.front().call == "G0ABC");
    REQUIRE(groups.front().band == "20M");
    REQUIRE(groups.front().mode == "USB");
    REQUIRE(groups.front().entries.size() == 2);
    // Entries ordered chronologically (qso_date, time_on ASC).
    REQUIRE(groups.front().entries[0].qsoDate == "20260101");
    REQUIRE(groups.front().entries[1].qsoDate == "20260815");
}

TEST_CASE("QsoRepository::QsosByDate returns a sparse, date-filtered count series", "[logbook]") {
    TempLogbookDir dir;
    QsoRepository repo(dir.path());
    std::string today = TodayUtcYyyymmdd();

    repo.InsertQso("ham", MakeQso("G0ABC", "20M", today, "090000"));
    repo.InsertQso("ham", MakeQso("DL1XYZ", "40M", today, "100000")); // same day - counts together
    repo.InsertQso("ham", MakeQso("M0DEF", "20M", "20180101", "110000")); // far outside any real "last N days" window

    auto series = repo.QsosByDate("ham", 30);
    REQUIRE(series.size() == 1); // only today has any QSOs within the window - the old row is excluded, not zero-filled
    REQUIRE(series.front().qsoDate == today);
    REQUIRE(series.front().count == 2);
}

TEST_CASE("QsoRepository::CheckDuplicateSince honours the date window", "[logbook]") {
    TempLogbookDir dir;
    QsoRepository repo(dir.path());
    repo.InsertQso("ham", MakeQso("G0ABC", "20M", "20200101"));

    REQUIRE_FALSE(repo.CheckDuplicateSince("ham", "G0ABC", "20M", "USB", std::string("20200102")).has_value());   // before the window
    auto inWindow = repo.CheckDuplicateSince("ham", "g0abc", "20M", "USB", std::string("20200101"));
    REQUIRE(inWindow.has_value());
    REQUIRE(inWindow->qsoDate == "20200101");
    REQUIRE(repo.CheckDuplicateSince("ham", "G0ABC", "20M", "USB", std::nullopt).has_value());                    // ever
    REQUIRE_FALSE(repo.CheckDuplicateSince("ham", "G0ABC", "40M", "USB", std::nullopt).has_value());              // other band
    REQUIRE_FALSE(repo.CheckDuplicateSince("ham", "G0ABC", "20M", "USB", std::nullopt, inWindow->id).has_value()); // itself
}

TEST_CASE("QsoRepository needed-multiplier and call-history queries", "[logbook]") {
    TempLogbookDir dir;
    QsoRepository repo(dir.path());
    Qso q = MakeQso("DL1ABC", "20M", "20250101");
    q.dxccName = "Germany";
    q.name = "Hans";
    q.gridSquare = "JO62";
    repo.InsertQso("ham", q);

    REQUIRE(repo.WorkedBeforeOnBandMode("ham", std::string("Germany"), std::string("20M"), std::string("USB")).worked);
    REQUIRE_FALSE(repo.WorkedBeforeOnBandMode("ham", std::string("Germany"), std::string("20M"), std::string("CW")).worked);
    REQUIRE_FALSE(repo.WorkedBeforeOnBandMode("ham", std::string("Germany"), std::string("40M"), std::string("USB")).worked);
    REQUIRE_FALSE(repo.WorkedBeforeOnBandMode("ham", std::string("France"), std::string("20M"), std::string("USB")).worked);

    auto last = repo.LastQsoWithCall("ham", "dl1abc");
    REQUIRE(last.has_value());
    REQUIRE(last->name == std::optional<std::string>("Hans"));
    REQUIRE(last->gridSquare == std::optional<std::string>("JO62"));
    REQUIRE_FALSE(repo.LastQsoWithCall("ham", "DL1ABD").has_value());
}
