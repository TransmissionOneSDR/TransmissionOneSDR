#include "hl2/logbook/qso_repository.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <sstream>
#include <stdexcept>

#include <sqlite3.h>

#ifdef _WIN32
#include <shlobj.h>
#include <windows.h>
#endif

namespace hl2::logbook {

namespace {

// Real schema - see this file's header remarks. grid_square/qsl_sent_via/
// qsl_rcvd_via added 2026-09-28 (feature audit gap fixes) - present here
// for a BRAND NEW database; kQsoMigrations just below brings an EXISTING
// database (created before these columns existed) up to date the same way.
constexpr const char* kQsoSchema = R"SQL(
CREATE TABLE IF NOT EXISTS qso (
  id            INTEGER PRIMARY KEY AUTOINCREMENT,
  call          TEXT NOT NULL,
  qso_date      TEXT NOT NULL,
  time_on       TEXT NOT NULL,
  time_off      TEXT,
  freq_khz      REAL,
  band          TEXT,
  mode          TEXT,
  rst_sent      TEXT,
  rst_rcvd      TEXT,
  tx_power_w    REAL,
  dxcc_name     TEXT,
  cb_channel    TEXT,
  name          TEXT,
  comment       TEXT,
  grid_square   TEXT,
  qsl_sent      TEXT DEFAULT 'N',
  qsl_sent_via  TEXT,
  qsl_rcvd      TEXT DEFAULT 'N',
  qsl_rcvd_via  TEXT,
  stx_string    TEXT,
  srx_string    TEXT,
  created_at    TEXT DEFAULT (datetime('now'))
);
CREATE INDEX IF NOT EXISTS idx_qso_call ON qso(call);
CREATE INDEX IF NOT EXISTS idx_qso_date ON qso(qso_date);
CREATE INDEX IF NOT EXISTS idx_qso_dxcc ON qso(dxcc_name);
CREATE INDEX IF NOT EXISTS idx_qso_band ON qso(band);
CREATE INDEX IF NOT EXISTS idx_qso_mode ON qso(mode);
)SQL";

// Additive migration for a database created BEFORE 2026-09-28 (so its
// `qso` table already exists without these 3 columns - kQsoSchema's own
// `CREATE TABLE IF NOT EXISTS` is a no-op there). Each ALTER is run
// unconditionally in OpenDatabase and its own "duplicate column name"
// error (the column already exists - a database created fresh with the
// new kQsoSchema above, or one already migrated on a previous launch) is
// swallowed - the standard idiomatic SQLite additive-migration pattern,
// no separate schema-version table needed for a change this small.
constexpr const char* kQsoMigrationColumns[] = {
    "ALTER TABLE qso ADD COLUMN grid_square TEXT",
    "ALTER TABLE qso ADD COLUMN qsl_sent_via TEXT",
    "ALTER TABLE qso ADD COLUMN qsl_rcvd_via TEXT",
    "ALTER TABLE qso ADD COLUMN stx_string TEXT",
    "ALTER TABLE qso ADD COLUMN srx_string TEXT",
};

std::string ToUpper(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return out;
}

/// UTC "today" as YYYYMMDD - the convention CheckDuplicateToday uses.
std::string TodayUtcYyyymmdd() {
    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tmUtc{};
#ifdef _WIN32
    gmtime_s(&tmUtc, &t);
#else
    gmtime_r(&t, &tmUtc);
#endif
    std::ostringstream oss;
    oss << std::put_time(&tmUtc, "%Y%m%d");
    return oss.str();
}

void ThrowOnError(sqlite3* db, int rc, const char* what) {
    if (rc != SQLITE_OK && rc != SQLITE_DONE && rc != SQLITE_ROW) {
        throw std::runtime_error(std::string(what) + ": " + (db ? sqlite3_errmsg(db) : "unknown sqlite error"));
    }
}

// Small RAII wrapper so every ExecuteXxx helper below doesn't need its own
// manual sqlite3_finalize on every early-return path.
class Stmt {
public:
    Stmt(sqlite3* db, const std::string& sql) {
        int rc = sqlite3_prepare_v2(db, sql.c_str(), -1, &_stmt, nullptr);
        ThrowOnError(db, rc, "sqlite3_prepare_v2");
        _db = db;
    }
    ~Stmt() { sqlite3_finalize(_stmt); }
    Stmt(const Stmt&) = delete;
    Stmt& operator=(const Stmt&) = delete;

    void BindText(int idx, const std::optional<std::string>& v) {
        if (v.has_value()) sqlite3_bind_text(_stmt, idx, v->c_str(), -1, SQLITE_TRANSIENT);
        else sqlite3_bind_null(_stmt, idx);
    }
    void BindText(int idx, const std::string& v) { sqlite3_bind_text(_stmt, idx, v.c_str(), -1, SQLITE_TRANSIENT); }
    void BindDouble(int idx, const std::optional<double>& v) {
        if (v.has_value()) sqlite3_bind_double(_stmt, idx, *v);
        else sqlite3_bind_null(_stmt, idx);
    }
    void BindInt64(int idx, int64_t v) { sqlite3_bind_int64(_stmt, idx, v); }
    void BindInt64(int idx, const std::optional<int64_t>& v) {
        if (v.has_value()) sqlite3_bind_int64(_stmt, idx, *v);
        else sqlite3_bind_null(_stmt, idx);
    }
    void BindInt(int idx, int v) { sqlite3_bind_int(_stmt, idx, v); }

    /// Returns true if a row is available (SQLITE_ROW), false at end
    /// (SQLITE_DONE). Throws on any other result.
    bool Step() {
        int rc = sqlite3_step(_stmt);
        if (rc == SQLITE_ROW) return true;
        if (rc == SQLITE_DONE) return false;
        ThrowOnError(_db, rc, "sqlite3_step");
        return false;
    }

    [[nodiscard]] std::optional<std::string> ColText(int idx) const {
        if (sqlite3_column_type(_stmt, idx) == SQLITE_NULL) return std::nullopt;
        const unsigned char* text = sqlite3_column_text(_stmt, idx);
        return std::string(reinterpret_cast<const char*>(text));
    }
    [[nodiscard]] std::optional<double> ColDouble(int idx) const {
        if (sqlite3_column_type(_stmt, idx) == SQLITE_NULL) return std::nullopt;
        return sqlite3_column_double(_stmt, idx);
    }
    [[nodiscard]] int64_t ColInt64(int idx) const { return sqlite3_column_int64(_stmt, idx); }
    [[nodiscard]] int ColInt(int idx) const { return sqlite3_column_int(_stmt, idx); }

    sqlite3_stmt* _stmt = nullptr;
    sqlite3* _db = nullptr;
};

/// Explicit column list, 2026-09-28 - replaces ListQso/GetQsoById's own
/// former `SELECT *`. Required once grid_square/qsl_sent_via/qsl_rcvd_via
/// existed: `ALTER TABLE ADD COLUMN` (kQsoMigrationColumns) always
/// appends new columns at the database's real physical end, regardless of
/// where kQsoSchema's own CREATE TABLE text places them - so a database
/// migrated from an older version has those 3 columns AFTER created_at,
/// while a brand-new database (created fresh from kQsoSchema, which lists
/// them earlier) has them in a different physical position. `SELECT *`
/// would silently return columns in whichever order the actual database
/// happens to have, breaking ReadQsoRow's fixed ordinals for one case or
/// the other. Naming every column explicitly sidesteps this entirely -
/// SQLite returns exactly the requested order regardless of physical
/// table layout, so ReadQsoRow's ordinals below are always correct.
constexpr const char* kQsoColumns =
    "id, call, qso_date, time_on, time_off, freq_khz, band, mode, rst_sent, rst_rcvd, "
    "tx_power_w, dxcc_name, cb_channel, name, comment, grid_square, qsl_sent, qsl_sent_via, "
    "qsl_rcvd, qsl_rcvd_via, created_at, stx_string, srx_string";

/// Column order matches kQsoColumns above exactly - see its own remarks.
Qso ReadQsoRow(const Stmt& s) {
    Qso q;
    q.id = s.ColInt64(0);
    q.call = s.ColText(1).value_or("");
    q.qsoDate = s.ColText(2).value_or("");
    q.timeOn = s.ColText(3).value_or("");
    q.timeOff = s.ColText(4);
    q.freqKhz = s.ColDouble(5);
    q.band = s.ColText(6);
    q.mode = s.ColText(7);
    q.rstSent = s.ColText(8);
    q.rstRcvd = s.ColText(9);
    q.txPowerW = s.ColDouble(10);
    q.dxccName = s.ColText(11);
    q.cbChannel = s.ColText(12);
    q.name = s.ColText(13);
    q.comment = s.ColText(14);
    q.gridSquare = s.ColText(15);
    q.qslSent = s.ColText(16).value_or("N");
    q.qslSentVia = s.ColText(17);
    q.qslRcvd = s.ColText(18).value_or("N");
    q.qslRcvdVia = s.ColText(19);
    q.createdAt = s.ColText(20);
    q.stxString = s.ColText(21);
    q.srxString = s.ColText(22);
    return q;
}

} // namespace

std::filesystem::path DefaultLogbookDirectory() {
#ifdef _WIN32
    PWSTR path = nullptr;
    std::filesystem::path result;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &path))) {
        result = std::filesystem::path(path) / "HL2Controller";
    }
    if (path) CoTaskMemFree(path);
    if (!result.empty()) return result;
#endif
    // Non-Windows/failure fallback - never exercised on this Windows-only
    // app in practice, but keeps this function total.
    return std::filesystem::temp_directory_path() / "HL2Controller";
}

std::string QsoRepository::LogKeyForBand(const std::optional<std::string>& band) {
    if (band.has_value() && ToUpper(*band) == "11M") return "11m";
    return "ham";
}

QsoRepository::QsoRepository(std::optional<std::filesystem::path> directoryOverride) {
    std::filesystem::path dir = directoryOverride.value_or(DefaultLogbookDirectory());
    std::filesystem::create_directories(dir);

    OpenDatabase("11m", dir);
    OpenDatabase("ham", dir);
}

void QsoRepository::OpenDatabase(const std::string& key, const std::filesystem::path& dir) {
    std::filesystem::path path = dir / ("logbook_" + key + ".sqlite3");
    _dbPaths[key] = path;

    sqlite3* conn = nullptr;
    int rc = sqlite3_open(path.string().c_str(), &conn);
    if (rc != SQLITE_OK) {
        std::string msg = conn ? sqlite3_errmsg(conn) : "unknown sqlite error";
        if (conn) sqlite3_close(conn);
        throw std::runtime_error("QsoRepository: failed to open " + path.string() + ": " + msg);
    }

    char* errMsg = nullptr;
    sqlite3_exec(conn, "PRAGMA journal_mode=WAL;", nullptr, nullptr, &errMsg);
    if (errMsg) sqlite3_free(errMsg); // WAL pragma failing is non-fatal (e.g. read-only mount) - schema below still needs to succeed.

    rc = sqlite3_exec(conn, kQsoSchema, nullptr, nullptr, &errMsg);
    if (rc != SQLITE_OK) {
        std::string msg = errMsg ? errMsg : "unknown sqlite error";
        sqlite3_free(errMsg);
        sqlite3_close(conn);
        throw std::runtime_error("QsoRepository: failed to create schema in " + path.string() + ": " + msg);
    }

    // Additive migration for a database created before these columns
    // existed - see kQsoMigrationColumns's own remarks for why each
    // ALTER's "duplicate column name" failure is expected/harmless rather
    // than fatal (a fresh database, or one already migrated, already has
    // every column kQsoSchema's own CREATE TABLE just created above).
    for (const char* alterSql : kQsoMigrationColumns) {
        char* alterErr = nullptr;
        sqlite3_exec(conn, alterSql, nullptr, nullptr, &alterErr);
        if (alterErr) sqlite3_free(alterErr);
    }

    _connections[key] = conn;
}

QsoRepository::~QsoRepository() {
    for (auto& [key, conn] : _connections) {
        if (conn) sqlite3_close(conn);
    }
}

sqlite3* QsoRepository::Db(const std::string& logKey) const {
    auto it = _connections.find(logKey == "ham" ? "ham" : "11m");
    return it != _connections.end() ? it->second : nullptr;
}

std::filesystem::path QsoRepository::DbPath(const std::string& logKey) const {
    auto it = _dbPaths.find(logKey == "ham" ? "ham" : "11m");
    return it != _dbPaths.end() ? it->second : std::filesystem::path{};
}

namespace {
void BindQsoParams(Stmt& s, const Qso& q) {
    s.BindText(1, ToUpper(q.call));
    s.BindText(2, q.qsoDate);
    s.BindText(3, q.timeOn);
    s.BindText(4, q.timeOff);
    s.BindDouble(5, q.freqKhz);
    s.BindText(6, q.band);
    s.BindText(7, q.mode);
    s.BindText(8, q.rstSent);
    s.BindText(9, q.rstRcvd);
    s.BindDouble(10, q.txPowerW);
    s.BindText(11, q.dxccName);
    s.BindText(12, q.cbChannel);
    s.BindText(13, q.name);
    s.BindText(14, q.comment);
    s.BindText(15, q.gridSquare);
    s.BindText(16, q.qslSent);
    s.BindText(17, q.qslSentVia);
    s.BindText(18, q.qslRcvd);
    s.BindText(19, q.qslRcvdVia);
    s.BindText(20, q.stxString);
    s.BindText(21, q.srxString);
}
} // namespace

int64_t QsoRepository::InsertQso(const std::string& logKey, const Qso& q) {
    sqlite3* db = Db(logKey);
    Stmt s(db, R"SQL(
        INSERT INTO qso (call, qso_date, time_on, time_off, freq_khz, band, mode,
                          rst_sent, rst_rcvd, tx_power_w, dxcc_name, cb_channel, name, comment,
                          grid_square, qsl_sent, qsl_sent_via, qsl_rcvd, qsl_rcvd_via, stx_string, srx_string)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
    )SQL");
    BindQsoParams(s, q);
    s.Step();
    return sqlite3_last_insert_rowid(db);
}

UpdateResult QsoRepository::UpdateQso(const std::string& logKey, int64_t id, const Qso& q) {
    std::string newLogKey = LogKeyForBand(q.band);
    if (newLogKey != logKey) {
        // Cross-database move: the row
        // no longer belongs in `logKey`'s database once its band changed,
        // so delete-and-reinsert into the correct one rather than leaving
        // it stored under a database that no longer matches its own band.
        auto existing = GetQsoById(logKey, id);
        if (!existing.has_value()) return {false, std::nullopt, std::nullopt};
        // Insert FIRST, then delete: these are two separate databases, so there is no transaction around both, and the old order (delete, then
        // insert) lost the QSO for good if the insert threw (disk full, locked database). Now a failure leaves the original in place.
        int64_t newId = InsertQso(newLogKey, q);
        DeleteQso(logKey, id);
        return {true, newLogKey, newId};
    }

    Stmt s(Db(logKey), R"SQL(
        UPDATE qso SET call=?, qso_date=?, time_on=?, time_off=?,
            freq_khz=?, band=?, mode=?, rst_sent=?, rst_rcvd=?,
            tx_power_w=?, dxcc_name=?, cb_channel=?, name=?,
            comment=?, grid_square=?, qsl_sent=?, qsl_sent_via=?,
            qsl_rcvd=?, qsl_rcvd_via=?, stx_string=?, srx_string=?
        WHERE id=?
    )SQL");
    BindQsoParams(s, q);
    s.BindInt64(22, id);
    s.Step();
    return {false, std::nullopt, std::nullopt};
}

void QsoRepository::DeleteQso(const std::string& logKey, int64_t id) {
    Stmt s(Db(logKey), "DELETE FROM qso WHERE id = ?");
    s.BindInt64(1, id);
    s.Step();
}

std::vector<Qso> QsoRepository::ListQso(const std::string& logKey, const std::string& search, int limit) {
    sqlite3* db = Db(logKey);
    std::vector<Qso> results;
    if (!search.empty()) {
        Stmt s(db, std::string("SELECT ") + kQsoColumns + " FROM qso WHERE call LIKE ? OR dxcc_name LIKE ? ORDER BY qso_date DESC, time_on DESC LIMIT ?");
        std::string like = "%" + ToUpper(search) + "%";
        s.BindText(1, like);
        s.BindText(2, like);
        s.BindInt(3, limit);
        while (s.Step()) results.push_back(ReadQsoRow(s));
    } else {
        Stmt s(db, std::string("SELECT ") + kQsoColumns + " FROM qso ORDER BY qso_date DESC, time_on DESC LIMIT ?");
        s.BindInt(1, limit);
        while (s.Step()) results.push_back(ReadQsoRow(s));
    }
    return results;
}

std::optional<Qso> QsoRepository::GetQsoById(const std::string& logKey, int64_t id) {
    Stmt s(Db(logKey), std::string("SELECT ") + kQsoColumns + " FROM qso WHERE id = ?");
    s.BindInt64(1, id);
    if (!s.Step()) return std::nullopt;
    return ReadQsoRow(s);
}

std::optional<DuplicateResult> QsoRepository::CheckDuplicateToday(
    const std::string& logKey, const std::string& call, const std::optional<std::string>& band,
    const std::optional<std::string>& mode, std::optional<int64_t> excludeId) {
    if (call.empty()) return std::nullopt;
    std::string today = TodayUtcYyyymmdd();
    Stmt s(Db(logKey), R"SQL(
        SELECT id, time_on, mode FROM qso
        WHERE call = ?1 AND qso_date = ?2
          AND (?3 IS NULL OR band = ?3)
          AND (?4 IS NULL OR mode = ?4)
          AND (?5 IS NULL OR id != ?5)
        ORDER BY time_on DESC LIMIT 1
    )SQL");
    s.BindText(1, ToUpper(call));
    s.BindText(2, today);
    s.BindText(3, band);
    s.BindText(4, mode);
    s.BindInt64(5, excludeId);
    if (!s.Step()) return std::nullopt;
    DuplicateResult r;
    r.id = s.ColInt64(0);
    r.timeOn = s.ColText(1).value_or("");
    r.mode = s.ColText(2);
    return r;
}

std::optional<DuplicateResult> QsoRepository::CheckDuplicateSince(
    const std::string& logKey, const std::string& call, const std::optional<std::string>& band,
    const std::optional<std::string>& mode, const std::optional<std::string>& sinceDate, std::optional<int64_t> excludeId) {
    if (call.empty()) return std::nullopt;
    Stmt s(Db(logKey), R"SQL(
        SELECT id, time_on, mode, qso_date FROM qso
        WHERE call = ?1
          AND (?2 IS NULL OR qso_date >= ?2)
          AND (?3 IS NULL OR band = ?3)
          AND (?4 IS NULL OR mode = ?4)
          AND (?5 IS NULL OR id != ?5)
        ORDER BY qso_date DESC, time_on DESC LIMIT 1
    )SQL");
    s.BindText(1, ToUpper(call));
    s.BindText(2, sinceDate);
    s.BindText(3, band);
    s.BindText(4, mode);
    s.BindInt64(5, excludeId);
    if (!s.Step()) return std::nullopt;
    DuplicateResult r;
    r.id = s.ColInt64(0);
    r.timeOn = s.ColText(1).value_or("");
    r.mode = s.ColText(2);
    r.qsoDate = s.ColText(3).value_or("");
    return r;
}

WorkedBeforeResult QsoRepository::WorkedBefore(
    const std::string& logKey, const std::optional<std::string>& dxccName, const std::optional<std::string>& band) {
    if (!dxccName.has_value() || dxccName->empty()) return {};
    Stmt s(Db(logKey), R"SQL(
        SELECT COUNT(*) AS n, MIN(qso_date) AS first_date FROM qso
        WHERE dxcc_name = ?1 AND (?2 IS NULL OR band = ?2)
    )SQL");
    s.BindText(1, *dxccName);
    s.BindText(2, band);
    s.Step();
    WorkedBeforeResult r;
    r.count = s.ColInt(0);
    r.worked = r.count > 0;
    r.firstDate = s.ColText(1);
    return r;
}

WorkedBeforeResult QsoRepository::WorkedBeforeOnBandMode(
    const std::string& logKey, const std::optional<std::string>& dxccName, const std::optional<std::string>& band,
    const std::optional<std::string>& mode) {
    if (!dxccName.has_value() || dxccName->empty()) return {};
    Stmt s(Db(logKey), R"SQL(
        SELECT COUNT(*) AS n, MIN(qso_date) AS first_date FROM qso
        WHERE dxcc_name = ?1 AND (?2 IS NULL OR band = ?2) AND (?3 IS NULL OR mode = ?3)
    )SQL");
    s.BindText(1, *dxccName);
    s.BindText(2, band);
    s.BindText(3, mode);
    s.Step();
    WorkedBeforeResult r;
    r.count = s.ColInt(0);
    r.worked = r.count > 0;
    r.firstDate = s.ColText(1);
    return r;
}

std::optional<Qso> QsoRepository::LastQsoWithCall(const std::string& logKey, const std::string& call) {
    if (call.empty()) return std::nullopt;
    Stmt s(Db(logKey), std::string("SELECT ") + kQsoColumns + " FROM qso WHERE call = ?1 ORDER BY qso_date DESC, time_on DESC LIMIT 1");
    s.BindText(1, ToUpper(call));
    if (!s.Step()) return std::nullopt;
    return ReadQsoRow(s);
}

WorkedBeforeResult QsoRepository::CallsignWorkedBefore(
    const std::string& logKey, const std::string& call, const std::optional<std::string>& band) {
    if (call.empty()) return {};
    Stmt s(Db(logKey), R"SQL(
        SELECT COUNT(*) AS n, MIN(qso_date) AS first_date FROM qso
        WHERE call = ?1 AND (?2 IS NULL OR band = ?2)
    )SQL");
    s.BindText(1, ToUpper(call));
    s.BindText(2, band);
    s.Step();
    WorkedBeforeResult r;
    r.count = s.ColInt(0);
    r.worked = r.count > 0;
    r.firstDate = s.ColText(1);
    return r;
}

QsoStats QsoRepository::Stats(const std::string& logKey) {
    sqlite3* db = Db(logKey);
    QsoStats stats;
    {
        Stmt s(db, "SELECT COUNT(*) FROM qso");
        s.Step();
        stats.total = s.ColInt(0);
    }
    {
        Stmt s(db, "SELECT COUNT(DISTINCT dxcc_name) FROM qso WHERE dxcc_name IS NOT NULL");
        s.Step();
        stats.entities = s.ColInt(0);
    }
    {
        Stmt s(db, "SELECT band, COUNT(*) AS n FROM qso GROUP BY band ORDER BY n DESC");
        while (s.Step()) stats.byBand.push_back({s.ColText(0), s.ColInt(1)});
    }
    return stats;
}

QsoStatsDetailed QsoRepository::StatsDetailed(const std::string& logKey) {
    sqlite3* db = Db(logKey);
    QsoStatsDetailed d;
    d.basic = Stats(logKey);

    {
        Stmt s(db, "SELECT mode, COUNT(*) AS n FROM qso GROUP BY mode ORDER BY n DESC");
        while (s.Step()) d.byMode.push_back({s.ColText(0), s.ColInt(1)});
    }
    {
        Stmt s(db, "SELECT substr(time_on,1,2) AS hour, COUNT(*) AS n FROM qso GROUP BY hour ORDER BY hour");
        while (s.Step()) d.byHour.push_back({s.ColText(0).value_or(""), s.ColInt(1)});
    }
    {
        Stmt s(db, "SELECT dxcc_name, COUNT(*) AS n FROM qso WHERE dxcc_name IS NOT NULL GROUP BY dxcc_name ORDER BY n DESC LIMIT 10");
        while (s.Step()) d.topEntities.push_back({s.ColText(0).value_or(""), s.ColInt(1)});
    }
    {
        Stmt s(db, "SELECT COUNT(*) FROM qso WHERE qso_date = ?");
        s.BindText(1, TodayUtcYyyymmdd());
        s.Step();
        d.todayCount = s.ColInt(0);
    }
    {
        Stmt s(db, "SELECT COUNT(*) FROM qso WHERE qsl_sent = 'Y'");
        s.Step();
        d.qslSentCount = s.ColInt(0);
    }
    {
        Stmt s(db, "SELECT COUNT(*) FROM qso WHERE qsl_rcvd = 'Y'");
        s.Step();
        d.qslRcvdCount = s.ColInt(0);
    }
    return d;
}

std::vector<std::string> QsoRepository::WorkedEntities() {
    std::vector<std::string> result;
    Stmt s(Db("11m"), "SELECT DISTINCT dxcc_name FROM qso WHERE band = '11M' AND dxcc_name IS NOT NULL");
    while (s.Step()) {
        auto name = s.ColText(0);
        if (name.has_value()) result.push_back(*name);
    }
    return result;
}

std::vector<std::string> QsoRepository::WorkedHamEntities() {
    std::vector<std::string> result;
    Stmt s(Db("ham"), "SELECT DISTINCT dxcc_name FROM qso WHERE dxcc_name IS NOT NULL");
    while (s.Step()) {
        auto name = s.ColText(0);
        if (name.has_value()) result.push_back(*name);
    }
    return result;
}

std::vector<std::string> QsoRepository::ConfirmedEntities() {
    std::vector<std::string> result;
    Stmt s(Db("11m"), "SELECT DISTINCT dxcc_name FROM qso WHERE band = '11M' AND dxcc_name IS NOT NULL AND qsl_rcvd = 'Y'");
    while (s.Step()) {
        auto name = s.ColText(0);
        if (name.has_value()) result.push_back(*name);
    }
    return result;
}

std::vector<std::string> QsoRepository::ConfirmedHamEntities() {
    std::vector<std::string> result;
    Stmt s(Db("ham"), "SELECT DISTINCT dxcc_name FROM qso WHERE dxcc_name IS NOT NULL AND qsl_rcvd = 'Y'");
    while (s.Step()) {
        auto name = s.ColText(0);
        if (name.has_value()) result.push_back(*name);
    }
    return result;
}

std::vector<DuplicateGroup> QsoRepository::FindDuplicates(const std::string& logKey) {
    // Two passes: first find every (call, band, mode) combination with 2+
    // rows, then fetch that combination's own rows - simpler than a single
    // JOIN-and-collapse query, and this only ever runs on-demand (a button
    // click), not on a hot path, so the extra round trips don't matter.
    std::vector<DuplicateGroup> groups;
    Stmt s(Db(logKey), R"SQL(
        SELECT call, band, mode, COUNT(*) AS n FROM qso
        GROUP BY call, band, mode
        HAVING n >= 2
        ORDER BY call
    )SQL");
    struct Key { std::string call; std::optional<std::string> band; std::optional<std::string> mode; };
    std::vector<Key> keys;
    while (s.Step()) {
        keys.push_back({s.ColText(0).value_or(""), s.ColText(1), s.ColText(2)});
    }
    for (const auto& k : keys) {
        DuplicateGroup g;
        g.call = k.call;
        g.band = k.band;
        g.mode = k.mode;
        Stmt rows(Db(logKey), R"SQL(
            SELECT id, qso_date, time_on FROM qso
            WHERE call = ?1 AND (?2 IS NULL AND band IS NULL OR band = ?2) AND (?3 IS NULL AND mode IS NULL OR mode = ?3)
            ORDER BY qso_date, time_on
        )SQL");
        rows.BindText(1, k.call);
        rows.BindText(2, k.band);
        rows.BindText(3, k.mode);
        while (rows.Step()) {
            g.entries.push_back({rows.ColInt64(0), rows.ColText(1).value_or(""), rows.ColText(2).value_or("")});
        }
        groups.push_back(std::move(g));
    }
    return groups;
}

std::vector<DateCount> QsoRepository::QsosByDate(const std::string& logKey, int days) {
    std::vector<DateCount> result;
    // qso_date is YYYYMMDD text, so a plain string >= comparison against
    // "today minus N days" (also YYYYMMDD) sorts/compares correctly - same
    // convention TodayUtcYyyymmdd/CheckDuplicateToday already rely on.
    // Not std::max here - this file's own #include <windows.h> below (no
    // NOMINMAX) redefines max as a macro, breaking any std::max(...) call
    // written after that #include with a "'(' illegal token on right side
    // of '::'" error - a plain conditional sidesteps it entirely.
    int daysBack = (days > 1) ? (days - 1) : 0;
    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now - std::chrono::hours(24 * daysBack));
    std::tm tmUtc{};
#ifdef _WIN32
    gmtime_s(&tmUtc, &t);
#else
    gmtime_r(&t, &tmUtc);
#endif
    std::ostringstream oss;
    oss << std::put_time(&tmUtc, "%Y%m%d");
    std::string cutoff = oss.str();

    Stmt s(Db(logKey), "SELECT qso_date, COUNT(*) AS n FROM qso WHERE qso_date >= ? GROUP BY qso_date ORDER BY qso_date");
    s.BindText(1, cutoff);
    while (s.Step()) result.push_back({s.ColText(0).value_or(""), s.ColInt(1)});
    return result;
}

} // namespace hl2::logbook
