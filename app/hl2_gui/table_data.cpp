#include "table_data.hpp"

#include <QDateTime>
#include <QTimeZone>

#include "contact_time.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

#include "digital_decode_row.hpp"
#include "hl2/swl/eibi.hpp"
#include "vfo_favorites.hpp"

namespace hl2::gui::tabledata {

namespace {

std::string UpperCopy(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return out;
}

std::string TrimCopy(const std::string& s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

} // namespace

// ---- DX spots ------------------------------------------------------------------------------------------------------------------------

const std::vector<Column>& DxSpotColumns() {
    static const std::vector<Column> columns = {
        {"time", "Time", false, false}, {"age", "Age", false, true},   {"call", "Call", false, false},       {"freq", "Freq", true, true},
        {"band", "Band", false, false}, {"mode", "Mode", false, false}, {"spotter", "Spotter", false, false}, {"comment", "Comment", false, false},
        {"theirtime", "Their time", false, false},
    };
    return columns;
}

QString FormatSpotTime(const std::string& hhmm) {
    if (hhmm.size() != 4) return QString::fromUtf8("\xE2\x80\x94");
    return QString("%1:%2").arg(QString::fromStdString(hhmm.substr(0, 2)), QString::fromStdString(hhmm.substr(2, 2)));
}

QString FormatSpotFrequency(double freqKhz) { return QString::number(freqKhz / 1000.0, 'f', 3) + " MHz"; }

QString FormatSpotAge(std::chrono::seconds age) {
    const long long secs = std::max<long long>(0, age.count());
    if (secs < 60) return QString("%1s").arg(secs);
    if (secs < 3600) return QString("%1m").arg(secs / 60);
    return QString("%1h%2m").arg(secs / 3600).arg(secs % 3600 / 60, 2, 10, QChar('0'));
}

QStringList DxSpotCells(const hl2::dxcluster::Spot& spot, std::chrono::system_clock::time_point now) {
    const auto age = std::chrono::duration_cast<std::chrono::seconds>(now - spot.timestamp);
    return {FormatSpotTime(spot.time),
            FormatSpotAge(age),
            QString::fromStdString(spot.dx),
            FormatSpotFrequency(spot.freqKhz),
            QString::fromStdString(spot.band),
            QString::fromStdString(spot.mode),
            QString::fromStdString(spot.spotter),
            QString::fromStdString(spot.comment),
            ShortContactTime(QString::fromStdString(spot.dx), QString::fromStdString(spot.band),
                             QDateTime::fromMSecsSinceEpoch(std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count(),
                                                            QTimeZone::UTC))};
}

bool DxSpotMatches(const hl2::dxcluster::Spot& spot, const DxFilter& filter) {
    if (filter.band != "ALL" && !filter.band.isEmpty() && QString::fromStdString(spot.band) != filter.band) return false;
    if (filter.mode != "ALL" && !filter.mode.isEmpty() && QString::fromStdString(spot.mode) != filter.mode) return false;
    const std::string call = UpperCopy(TrimCopy(filter.call.toStdString()));
    if (!call.empty() && UpperCopy(spot.dx + spot.spotter).find(call) == std::string::npos) return false;
    return true;
}

QString DxFilterSummary(const DxFilter& filter) {
    QStringList parts;
    if (filter.band != "ALL" && !filter.band.isEmpty()) parts << filter.band;
    if (filter.mode != "ALL" && !filter.mode.isEmpty()) parts << filter.mode;
    if (const QString call = filter.call.trimmed(); !call.isEmpty()) parts << "call contains " + call;
    return parts.join(", ");
}

bool SpotTunable(const hl2::dxcluster::Spot& spot) { return spot.freqKhz >= 100.0 && spot.freqKhz <= 60'000.0; }

// ---- Digital decodes -----------------------------------------------------------------------------------------------------------------

const std::vector<Column>& DecodeColumns() {
    static const std::vector<Column> columns = {
        {"utc", "UTC", false, true}, {"mode", "Mode", false, false}, {"snr", "SNR (dB)", true, true}, {"freq", "Freq (MHz)", true, true}, {"message", "Message", false, false},
    };
    return columns;
}

QString FormatDecodeTime(const QDateTime& utc, const QString& mode) { return utc.toUTC().toString(mode == "WSPR" ? "hh:mm" : "hh:mm:ss"); }

QString FormatDecodeFrequency(double freqHz) { return freqHz > 0.0 ? QString::number(freqHz / 1'000'000.0, 'f', 6) : QString("-"); }

QStringList DecodeCells(const DigitalDecodeRow& row) {
    return {FormatDecodeTime(row.utc, row.mode), row.mode, QString::number(qRound(row.snrDb)), FormatDecodeFrequency(row.freqHz), row.message};
}

bool DecodeMatches(const QString& mode, const DecodeFilter& filter) {
    // PSK31, PSK63, PSK125, PSK250, PSK500 and QPSK31 all belong to the PSK tick (a bare "PSK" is not a mode).
    const auto isPsk = [&mode] {
        const int skip = mode.startsWith("QPSK") ? 4 : (mode.startsWith("PSK") ? 3 : 0);
        if (skip == 0 || mode.size() == skip) return false;
        for (int i = skip; i < mode.size(); ++i)
            if (!mode[i].isDigit()) return false;
        return true;
    };
    return (mode == "FT8" && filter.ft8) || (mode == "FT4" && filter.ft4) || (mode == "WSPR" && filter.wspr) || (mode == "JTTY" && filter.jtty) ||
           (mode == "CW" && filter.cw) || (mode == "JT9" && filter.jt9) || (mode == "JT65" && filter.jt65) ||
           (mode == "RTTY" && filter.rtty) || (isPsk() && filter.psk31);
}

// ---- VFO Favorites -------------------------------------------------------------------------------------------------------------------

const std::vector<Column>& FavoriteColumns() {
    static const std::vector<Column> columns = {
        {"slot", "#", true, true}, {"freq", "Frequency (MHz)", true, true}, {"mode", "Mode", false, false}, {"notes", "Notes", false, false},
    };
    return columns;
}

QString FormatFavoriteFrequency(double mhz) {
    if (mhz <= 0.0) return QString();
    // 11 m / CB (26.500 - 27.999 MHz) is quoted to the kHz (27.385), as on a CB; other bands keep 6 decimals. An off-kHz value keeps all its digits.
    const bool cb = mhz >= 26.5 && mhz <= 27.999;
    const bool wholeKhz = std::abs(mhz * 1000.0 - std::round(mhz * 1000.0)) < 1e-4;
    return QString::number(mhz, 'f', cb && wholeKhz ? 3 : 6);
}

QString FavoriteFrequencyText(const VfoFavoriteSlot& favorite) {
    if (favorite.ToMhz <= 0.0) return FormatFavoriteFrequency(favorite.FrequencyMhz);
    // A range is written short so it leaves room for the note: spare zeros are dropped (144-146, 446.00625-446.19375).
    const auto brief = [](double mhz) {
        QString text = QString::number(mhz, 'f', 5);
        while (text.endsWith('0')) text.chop(1);
        if (text.endsWith('.')) text.chop(1);
        return text;
    };
    return brief(favorite.FrequencyMhz) + "-" + brief(favorite.ToMhz);
}

QStringList FavoriteCells(int slot, const VfoFavoriteSlot& favorite, const QString& modeName) {
    return {QString::number(slot + 1), FavoriteFrequencyText(favorite), modeName, favorite.Notes};
}

// ---- Shortwave stations -----------------------------------------------------------------------------------------------------------------

const std::vector<Column>& SwlColumns() {
    static const std::vector<Column> columns = {
        {"freq", "kHz", true, true}, {"station", "Station", false, false}, {"lang", "Language", false, false}, {"target", "Target", false, false},
        {"country", "Country", false, false}, {"from", "From (UTC)", true, true}, {"to", "To (UTC)", true, true},
    };
    return columns;
}

namespace {
QString SwlTime(int minute) {
    if (minute >= 1440) minute = 0;
    return QString("%1:%2").arg(minute / 60, 2, 10, QChar('0')).arg(minute % 60, 2, 10, QChar('0'));
}
} // namespace

QStringList SwlCells(const hl2::swl::EibiEntry& e) {
    return {QString::number(e.khz, 'f', e.khz == static_cast<long long>(e.khz) ? 0 : 1), QString::fromStdString(e.station),
            QString::fromStdString(hl2::swl::LanguageName(e.language)), QString::fromStdString(e.target), QString::fromStdString(e.country),
            SwlTime(e.startMinute), SwlTime(e.endMinute)};
}

bool SwlMatchesText(const hl2::swl::EibiEntry& e, const QString& text) {
    if (text.isEmpty()) return true;
    return QString::fromStdString(e.station).contains(text, Qt::CaseInsensitive) || QString::fromStdString(e.language).contains(text, Qt::CaseInsensitive) ||
           QString::fromStdString(hl2::swl::LanguageName(e.language)).contains(text, Qt::CaseInsensitive) ||
           QString::fromStdString(e.target).contains(text, Qt::CaseInsensitive) || QString::fromStdString(e.country).contains(text, Qt::CaseInsensitive);
}

// ---- FreeDV Reporter stations ----------------------------------------------------------------------------------------------------------

const std::vector<Column>& FreeDvColumns() {
    static const std::vector<Column> columns = {
        {"call", "Callsign", false, false}, {"grid", "Grid", false, false}, {"freq", "Frequency (MHz)", true, true}, {"mode", "Mode", false, false},
        {"status", "Status", false, false}, {"place", "Location", false, false},
    };
    return columns;
}

// ---- CW Skimmer lines ------------------------------------------------------------------------------------------------------------------

const std::vector<Column>& CwSkimmerColumns() {
    static const std::vector<Column> columns = {
        {"utc", "UTC", false, false}, {"freq", "Frequency (kHz)", true, true}, {"wpm", "WPM", true, true}, {"snr", "SNR (dB)", true, true},
        {"text", "Text", false, false},
    };
    return columns;
}

// ---- The HUDs that stand in for whole windows -------------------------------------------------------------------------------------------

namespace {
const std::vector<Column>& WindowListColumns(int kind) {
    static const std::vector<Column> heard = {{"time", "Time (UTC)", false, false}, {"call", "Heard by", false, false}, {"grid", "Locator", false, false},
                                              {"band", "Band", false, false}, {"mode", "Mode", false, false}, {"snr", "SNR dB", true, true},
                                              {"km", "Distance km", true, true}, {"bearing", "Bearing", true, true}};
    static const std::vector<Column> slices = {{"slice", "Slice", false, false}, {"freq", "MHz", true, true}, {"mode", "Mode", false, false},
                                               {"width", "Width", true, true}, {"note", "Where", false, false}};
    static const std::vector<Column> txLog = {{"band", "Band", false, false}, {"samples", "Samples (s)", true, true}, {"avgw", "Avg W", true, true},
                                              {"peakw", "Peak W", true, true}, {"avgswr", "Avg SWR", true, true}, {"peakswr", "Peak SWR", true, true},
                                              {"last", "Last used (UTC)", false, true}};
    static const std::vector<Column> reminders = {{"starts", "Starts (UTC)", false, true}, {"ends", "Ends (UTC)", false, true}, {"type", "Type", false, false},
                                                  {"event", "Event", false, false}};
    static const std::vector<Column> stats = {{"item", "Item", false, false}, {"value", "Value", true, true}};
    static const std::vector<Column> captions = {{"time", "Time", false, false}, {"text", "Caption", false, false}};
    if (kind == 23) return heard;
    if (kind == 24) return slices;
    if (kind == 25) return txLog;
    if (kind == 26) return reminders;
    if (kind == 27) return stats;
    return captions;
}
}  // namespace

QString WindowKindName(int kind) {
    if (kind == 22) return "CW Skimmer";
    if (kind == 23) return "Where I'm Heard";
    if (kind == 24) return "Slices";
    if (kind == 25) return "TX Log";
    if (kind == 26) return "Reminders and events";
    if (kind == 27) return "Logbook stats";
    if (kind == 28) return "Live captions";
    if (kind == 29) return "Camera";
    if (kind == 30) return "YouTube chat";
    if (kind == 31) return "PSK Reporter map";
    if (kind == 32) return "Loupedeck CT layout";
    if (kind == 33) return "TX meter board";
    if (kind == 34) return "RX meter board";
    if (kind == 35) return "Decode board";
    if (kind == 36) return "DX spot board";
    if (kind == 37) return "PureSignal board";
    if (kind == 38) return "Live captions board";
    if (kind == 39) return "Round dial";
    if (kind == 40) return "World clocks";
    if (kind == 41) return "Effect meters";
    if (kind == 42) return "Audio interface panel";
    if (kind == 43) return "Audio interface panel (Solo)";
    if (kind == 44) return "CPU and network monitor";
    if (kind == 45) return "Cross-needle power and SWR";
    if (kind == 46) return "Quick SWR sweep";
    if (kind == 47) return "DAB Radio";
    return {};
}

// ---- Column choice -------------------------------------------------------------------------------------------------------------------

QStringList DefaultColumnIds(int kind) {
    if (kind == 6) return {"utc", "mode", "snr", "freq", "message"};
    if (kind == 7) return {"slot", "freq", "mode", "notes"};
    if (kind == 14) return {"freq", "station", "lang", "target"};
    if (kind == 17) return {"call", "grid", "place", "freq", "mode", "status"};
    if (kind == 22) return {"utc", "freq", "wpm", "snr", "text"};
    if (kind == 23) return {"time", "call", "band", "mode", "snr", "km"};
    if (kind == 25) return {"band", "avgw", "peakw", "avgswr", "peakswr", "last"};
    if (kind == 26) return {"starts", "type", "event"};
    if (kind == 24 || kind == 27 || kind == 28) {
        QStringList ids;
        for (const Column& column : WindowListColumns(kind)) ids << column.id;
        return ids;
    }
    return {"time", "call", "theirtime", "freq", "mode", "comment"};
}

const std::vector<Column>& ColumnsForKind(int kind) {
    if (kind == 6) return DecodeColumns();
    if (kind == 7) return FavoriteColumns();
    if (kind == 14) return SwlColumns();
    if (kind == 17) return FreeDvColumns();
    if (kind == 22) return CwSkimmerColumns();
    if (kind >= 23 && kind <= 28) return WindowListColumns(kind);
    return DxSpotColumns();
}

std::vector<int> ResolveColumns(int kind, const QStringList& wantedIds) {
    const auto& columns = ColumnsForKind(kind);
    auto resolve = [&](const QStringList& ids) {
        std::vector<int> out;
        for (const QString& id : ids) {
            for (int i = 0; i < static_cast<int>(columns.size()); ++i) {
                if (columns[static_cast<size_t>(i)].id == id && std::find(out.begin(), out.end(), i) == out.end()) out.push_back(i);
            }
        }
        return out;
    };
    std::vector<int> chosen = resolve(wantedIds);
    if (chosen.empty()) chosen = resolve(DefaultColumnIds(kind));
    return chosen;
}

// ---- HUD item kinds and on/off buttons -----------------------------------------------------------------------------------------------

bool IsKnownKind(int kind) { return kind >= 0 && kind <= 47; }
bool IsEqKind(int kind) { return kind >= 3 && kind <= 5; }
bool IsListKind(int kind) { return (kind >= 6 && kind <= 8) || kind == 14 || kind == 17 || (kind >= 22 && kind <= 28); }
bool IsViewKind(int kind) { return kind >= 29 && kind <= 47; }
bool IsToggleKind(int kind) { return kind == 9; }
bool IsSpectrumKind(int kind) { return kind == 10; }
bool IsRotatorKind(int kind) { return kind == 11; }
bool IsAntennaKind(int kind) { return kind == 12; }
bool IsAmplifierKind(int kind) { return kind == 13; }
bool IsMapKind(int kind) { return kind == 15; }
bool IsBeaconKind(int kind) { return kind == 16; }
bool IsVoiceKeyerKind(int kind) { return kind == 18; }
bool IsQslKind(int kind) { return kind == 19; }
bool IsSstvKind(int kind) { return kind == 20; }
bool IsPureSignalKind(int kind) { return kind == 21; }

const std::vector<Toggle>& Toggles() {
    static const std::vector<Toggle> toggles = {
        {"nr", "NR", false},   {"nr2", "NR2", false},     {"nb1", "NB1", true},          {"nb2", "NB2", true},
        {"notch", "Notch", false}, {"snb", "SNB", false}, {"squelch", "Squelch", false}, {"amsquelch", "AM Squelch", false},
    };
    return toggles;
}

std::vector<int> ResolveToggles(int rx, const QStringList& wantedIds) {
    const auto& all = Toggles();
    std::vector<int> out;
    auto add = [&](const QString& id) {
        for (int i = 0; i < static_cast<int>(all.size()); ++i) {
            const Toggle& t = all[static_cast<size_t>(i)];
            if (t.id == id && !(rx == 2 && t.rx1Only) && std::find(out.begin(), out.end(), i) == out.end()) out.push_back(i);
        }
    };
    for (const QString& id : wantedIds) add(id);
    if (out.empty() && wantedIds.isEmpty()) {
        for (const Toggle& t : all) add(t.id);
    }
    return out;
}

} // namespace hl2::gui::tabledata
