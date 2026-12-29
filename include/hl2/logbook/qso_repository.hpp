#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

struct sqlite3;

// Logbook Phase 1 (2026-08-13, the project plan) - the real
// schema (verbatim below). Plain C SQLite API
// (sqlite3.h), no ORM wrapper - matches this project's own "reuse what's
// there, don't add abstraction" discipline (see vcpkg.json's own sqlite3
// entry).
//
// Two independent SQLite databases (NOT one table filtered by band) -
// `logbook_ham.sqlite3` / `logbook_11m.sqlite3`, chosen by a QSO's OWN
// `band` field via LogKeyForBand ("11M" -> "11m" log, everything else ->
// "ham" log). By default this points at the operator's real logbook files
// (`%LOCALAPPDATA%\HL2Controller\logbook_{ham,11m}.sqlite3` - see
// DefaultLogbookDirectory; the folder name is kept from earlier versions so
// existing logs keep working).
//
// CRITICAL: automated tests must NEVER default-construct this class - use
// the directoryOverride constructor parameter to point at a fresh,
// per-test temporary directory instead (see tests/logbook/
// qso_repository_tests.cpp). This class never deletes or truncates a
// database itself; DeleteQso only removes a single row.
namespace hl2::logbook {

/// One logged contact.
/// std::optional models nullable fields (a QSO with
/// no name/comment/etc. is normal, not an error).
struct Qso {
    int64_t id = 0;
    std::string call;
    /// YYYYMMDD, UTC - sorts correctly as text, matches ADIF's own QSO_DATE format.
    std::string qsoDate;
    /// HHMMSS, UTC.
    std::string timeOn;
    std::optional<std::string> timeOff;
    std::optional<double> freqKhz;
    std::optional<std::string> band;
    std::optional<std::string> mode;
    std::optional<std::string> rstSent;
    std::optional<std::string> rstRcvd;
    std::optional<double> txPowerW;
    std::optional<std::string> dxccName;
    std::optional<std::string> cbChannel;
    std::optional<std::string> name;
    std::optional<std::string> comment;
    /// Maidenhead grid square of the worked station, 2026-09-28 (real gap
    /// found in a feature audit: "Best DX" distance in Stats was using the
    /// worked station's looked-up COUNTRY centre, not the real station,
    /// since no per-QSO location field existed). Free text, not validated
    /// against MaidenheadToLatLon's own 4/6/8-char format here - an
    /// unparsable value just means this QSO falls back to the old
    /// country-centre distance estimate, same as before this field existed.
    std::optional<std::string> gridSquare;
    std::string qslSent = "N";
    /// Which channel a sent/received QSL actually went through - a second
    /// audit gap: qsl_sent/qsl_rcvd were a blunt Y/N with no way to tell
    /// paper from LoTW from eQSL from Club Log, which matters since
    /// different award programs (ARRL DXCC, Club Log) accept different
    /// confirmation channels. Free text (a small preset list in the GUI:
    /// Paper/LoTW/eQSL/Club Log/Other), optional - unset means "unknown
    /// channel", not "none", so existing QSOs with a plain qsl_sent/
    /// qsl_rcvd='Y' from before this field existed aren't misread as
    /// having no confirmation at all.
    std::optional<std::string> qslSentVia;
    std::string qslRcvd = "N";
    std::optional<std::string> qslRcvdVia;
    /// Contest exchange sent / received (ADIF STX_STRING / SRX_STRING), e.g. "001" or "59 14". Used by the Cabrillo export.
    std::optional<std::string> stxString;
    std::optional<std::string> srxString;
    std::optional<std::string> createdAt;
};

struct WorkedBeforeResult {
    bool worked = false;
    int count = 0;
    std::optional<std::string> firstDate;
};

struct DuplicateResult {
    int64_t id = 0;
    std::string qsoDate; // YYYYMMDD
    std::string timeOn;
    std::optional<std::string> mode;
};

struct BandCount {
    std::optional<std::string> band;
    int count = 0;
};

struct QsoStats {
    int total = 0;
    int entities = 0;
    std::vector<BandCount> byBand;
};

struct ModeCount {
    std::optional<std::string> mode;
    int count = 0;
};

struct HourCount {
    std::string hour;
    int count = 0;
};

struct EntityCount {
    std::string dxccName;
    int count = 0;
};

/// One QSO in a duplicate group - see QsoRepository::FindDuplicates.
struct DuplicateGroupEntry {
    int64_t id = 0;
    std::string qsoDate;
    std::string timeOn;
};

/// A group of 2+ QSOs sharing the same call+band+mode, regardless of
/// date - see FindDuplicates's own remarks.
struct DuplicateGroup {
    std::string call;
    std::optional<std::string> band;
    std::optional<std::string> mode;
    std::vector<DuplicateGroupEntry> entries;
};

/// One day's QSO count - see QsoRepository::QsosByDate.
struct DateCount {
    std::string qsoDate; // YYYYMMDD
    int count = 0;
};

/// Stats Window Phase 1 (2026-08-14) - richer stats than plain QsoStats
/// (see StatsDetailed's own remarks for the exact queries backing each field).
struct QsoStatsDetailed {
    QsoStats basic;
    std::vector<ModeCount> byMode;
    std::vector<HourCount> byHour;
    std::vector<EntityCount> topEntities;
    int todayCount = 0;
    int qslSentCount = 0;
    int qslRcvdCount = 0;
};

/// Result of UpdateQso - a (bool Moved, string?
/// NewLogKey, long? NewId) tuple return. `moved` is true when the edit
/// changed the QSO's band across the 11M/ham boundary, in which case the
/// row was deleted from `logKey`'s database and re-inserted (with a new
/// id) into `newLogKey`'s database instead of being updated in place.
struct UpdateResult {
    bool moved = false;
    std::optional<std::string> newLogKey;
    std::optional<int64_t> newId;
};

/// The real `%LOCALAPPDATA%\HL2Controller` logbook folder -
/// resolved via the raw Windows known-folder API, deliberately NOT via
/// QStandardPaths::AppLocalDataLocation (which would resolve under the
/// QCoreApplication org/app name, a different folder that would silently
/// miss existing logs).
[[nodiscard]] std::filesystem::path DefaultLogbookDirectory();

class QsoRepository {
public:
    /// directoryOverride: real app code should leave this empty (defaults
    /// to DefaultLogbookDirectory(), the real HL2Controller
    /// folder). Tests MUST pass a fresh temporary directory here - never
    /// touch the real files (see this header's own top-of-file remarks).
    explicit QsoRepository(std::optional<std::filesystem::path> directoryOverride = std::nullopt);
    ~QsoRepository();

    QsoRepository(const QsoRepository&) = delete;
    QsoRepository& operator=(const QsoRepository&) = delete;

    /// A QSO's own band decides which database it belongs in - the single
    /// source of truth for that routing (case-insensitive "11M" match).
    [[nodiscard]] static std::string LogKeyForBand(const std::optional<std::string>& band);

    /// Returns the new row's id.
    int64_t InsertQso(const std::string& logKey, const Qso& q);

    /// See UpdateResult's own remarks for the cross-database "move" case.
    UpdateResult UpdateQso(const std::string& logKey, int64_t id, const Qso& q);

    void DeleteQso(const std::string& logKey, int64_t id);

    /// search: free-text filter against call/dxcc_name (case-insensitive
    /// substring, matches SQL LIKE %search%). Empty string lists
    /// everything (up to limit). Newest first (qso_date DESC, time_on DESC).
    [[nodiscard]] std::vector<Qso> ListQso(const std::string& logKey, const std::string& search = "", int limit = 500);

    [[nodiscard]] std::optional<Qso> GetQsoById(const std::string& logKey, int64_t id);

    /// Same call + band + mode, already logged today (UTC) - excludeId
    /// lets editing an existing QSO skip flagging itself as its own
    /// duplicate.
    [[nodiscard]] std::optional<DuplicateResult> CheckDuplicateToday(
        const std::string& logKey, const std::string& call, const std::optional<std::string>& band,
        const std::optional<std::string>& mode, std::optional<int64_t> excludeId = std::nullopt);

    /// Same call + band + mode logged on or after `sinceDate` (YYYYMMDD, UTC; nullopt = at any time) - the most recent one. Contests
    /// need "this contest" rather than "today"; excludeId lets an edited QSO skip itself.
    [[nodiscard]] std::optional<DuplicateResult> CheckDuplicateSince(
        const std::string& logKey, const std::string& call, const std::optional<std::string>& band,
        const std::optional<std::string>& mode, const std::optional<std::string>& sinceDate,
        std::optional<int64_t> excludeId = std::nullopt);

    /// Entity-level: has this DXCC/country been logged before on this band?
    [[nodiscard]] WorkedBeforeResult WorkedBefore(
        const std::string& logKey, const std::optional<std::string>& dxccName, const std::optional<std::string>& band);

    /// Entity + band + mode: has this country been logged on this exact band AND mode before? (NEW MODE hint.)
    [[nodiscard]] WorkedBeforeResult WorkedBeforeOnBandMode(
        const std::string& logKey, const std::optional<std::string>& dxccName, const std::optional<std::string>& band,
        const std::optional<std::string>& mode);

    /// The most recent QSO with exactly this callsign (any band or mode), for name/grid history.
    [[nodiscard]] std::optional<Qso> LastQsoWithCall(const std::string& logKey, const std::string& call);

    /// Station-level: has THIS EXACT callsign been logged before on this
    /// band? Distinct from WorkedBefore (entity-level) - added for DX
    /// Cluster Phase 1 (2026-08-14, the project plan).
    /// SpotStatus::Evaluate
    /// is the only caller today.
    [[nodiscard]] WorkedBeforeResult CallsignWorkedBefore(
        const std::string& logKey, const std::string& call, const std::optional<std::string>& band);

    [[nodiscard]] QsoStats Stats(const std::string& logKey);

    /// Stats Window Phase 1 (2026-08-14) - see QsoStatsDetailed's own
    /// remarks for the field-by-field query list. Also calls Stats(logKey)
    /// internally for the `basic` field.
    [[nodiscard]] QsoStatsDetailed StatsDetailed(const std::string& logKey);

    /// DXCC Award Progress (Stats Window Phase 1, 2026-08-14) - distinct
    /// dxcc_name values ever worked on the "11m" log, EXTRA-filtered to
    /// band = '11M' (not just log-scoped) - a stray non-11M row that
    /// somehow ended up in the 11m database, e.g. via manual DB editing,
    /// must not count as an 11M entity worked.
    [[nodiscard]] std::vector<std::string> WorkedEntities();

    /// Same idea as WorkedEntities but for the "ham" log, no band filter.
    [[nodiscard]] std::vector<std::string> WorkedHamEntities();

    /// CONFIRMED (qsl_rcvd='Y') entities, 2026-09-28 - real feature-audit
    /// gap: WorkedEntities/WorkedHamEntities count every entity ever
    /// WORKED, but an actual DXCC award needs CONFIRMED contacts. Same
    /// "11m" band='11M'-extra-filter / "ham" no-filter split as their
    /// WorkedEntities/WorkedHamEntities own twins.
    [[nodiscard]] std::vector<std::string> ConfirmedEntities();
    [[nodiscard]] std::vector<std::string> ConfirmedHamEntities();

    /// Whole-log duplicate scan, 2026-09-28 (real feature-audit gap:
    /// CheckDuplicateToday only ever compares against the SAME UTC day, so
    /// a log imported/merged from another source, or a QSO worked again
    /// weeks later without the operator noticing, was never flagged).
    /// Groups every call+band+mode combination with 2+ rows, regardless of
    /// date - a real duplicate for logging purposes (working the same
    /// station on the same band/mode twice is a dupe whether it happened
    /// the same day or a year apart), not a same-day-only check. Ordered
    /// by call.
    [[nodiscard]] std::vector<DuplicateGroup> FindDuplicates(const std::string& logKey);

    /// QSO count per UTC day for the last `days` days (including today),
    /// 2026-09-28 (real feature-audit gap: Stats had no activity-over-time
    /// view at all, only a live snapshot). Days with zero QSOs are NOT
    /// included in the result (a sparse list, not a dense zero-filled
    /// series) - the caller fills gaps if it wants a continuous axis.
    [[nodiscard]] std::vector<DateCount> QsosByDate(const std::string& logKey, int days = 30);

    /// Real on-disk path for a given log key - exposed for diagnostics/tests.
    [[nodiscard]] std::filesystem::path DbPath(const std::string& logKey) const;

private:
    [[nodiscard]] sqlite3* Db(const std::string& logKey) const;
    void OpenDatabase(const std::string& key, const std::filesystem::path& dir);

    std::unordered_map<std::string, sqlite3*> _connections;
    std::unordered_map<std::string, std::filesystem::path> _dbPaths;
};

} // namespace hl2::logbook
