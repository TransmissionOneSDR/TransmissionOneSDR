#include "hl2/logbook/csv.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>

namespace hl2::logbook {

namespace {

constexpr std::array<double, 40> kCbMhz = {
    26.965, 26.975, 26.985, 27.005, 27.015, 27.025, 27.035, 27.055, 27.065, 27.075,
    27.085, 27.105, 27.115, 27.125, 27.135, 27.155, 27.165, 27.175, 27.185, 27.205,
    27.215, 27.225, 27.255, 27.235, 27.245, 27.265, 27.275, 27.285, 27.295, 27.305,
    27.315, 27.325, 27.335, 27.345, 27.355, 27.365, 27.375, 27.385, 27.395, 27.405};

struct BandEdge { const char* name; double lo, hi; };
constexpr std::array<BandEdge, 13> kBandEdges = {{
    {"160M", 1800, 2000}, {"80M", 3500, 4000}, {"60M", 5250, 5450}, {"40M", 7000, 7300},
    {"30M", 10100, 10150}, {"20M", 14000, 14350}, {"17M", 18068, 18168}, {"15M", 21000, 21450},
    {"12M", 24890, 24990}, {"11M", 26500, 27999}, {"10M", 28000, 29700}, {"6M", 50000, 54000},
    {"2M", 144000, 148000}}};

std::string Trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

/// Lower-case letters and digits only: "QSO Date", "qso_date" -> "qsodate".
std::string Key(const std::string& s) {
    std::string k;
    for (char c : s)
        if (std::isalnum(static_cast<unsigned char>(c))) k += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return k;
}

std::string Upper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

bool AllDigits(const std::string& s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return std::isdigit(static_cast<unsigned char>(c)) != 0; });
}

bool ParseDouble(const std::string& text, double& out) {
    std::string t = Trim(text);
    if (t.empty()) return false;
    std::replace(t.begin(), t.end(), ',', '.'); // European decimal comma (only reached when the delimiter is not a comma)
    char* end = nullptr;
    out = std::strtod(t.c_str(), &end);
    return end != t.c_str() && *end == '\0' && std::isfinite(out);
}

std::string CsvField(const std::string& v) {
    if (v.find_first_of(",\"\r\n;") == std::string::npos) return v;
    std::string o = "\"";
    for (char c : v) {
        if (c == '"') o += '"';
        o += c;
    }
    return o + "\"";
}

std::vector<std::vector<std::string>> ParseRows(const std::string& text, char delim) {
    std::vector<std::vector<std::string>> rows;
    std::vector<std::string> row;
    std::string field;
    bool quoted = false, any = false;
    for (size_t i = 0; i < text.size(); ++i) {
        char c = text[i];
        if (quoted) {
            if (c == '"') {
                if (i + 1 < text.size() && text[i + 1] == '"') { field += '"'; ++i; }
                else quoted = false;
            } else field += c;
            continue;
        }
        if (c == '"' && field.empty()) { quoted = true; any = true; }
        else if (c == delim) { row.push_back(field); field.clear(); any = true; }
        else if (c == '\r' || c == '\n') {
            if (c == '\r' && i + 1 < text.size() && text[i + 1] == '\n') ++i;
            if (any || !field.empty()) { row.push_back(field); rows.push_back(row); }
            row.clear(); field.clear(); any = false;
        } else { field += c; any = true; }
    }
    if (any || !field.empty()) { row.push_back(field); rows.push_back(row); }
    return rows;
}

char DetectDelimiter(const std::string& text) {
    // Count candidates outside quotes on the first non-empty line.
    size_t lineEnd = text.find_first_of("\r\n");
    std::string line = text.substr(0, lineEnd);
    int comma = 0, semi = 0, tab = 0;
    bool q = false;
    for (char c : line) {
        if (c == '"') q = !q;
        else if (!q) { comma += c == ','; semi += c == ';'; tab += c == '\t'; }
    }
    if (tab > comma && tab > semi) return '\t';
    if (semi > comma) return ';';
    return ',';
}

struct DateParts { int a = 0, b = 0, c = 0; bool iso = false; bool valid = false; };

/// Splits a date text into three numbers. iso = year first.
DateParts SplitDate(const std::string& raw) {
    DateParts d;
    std::string t = Trim(raw);
    if (AllDigits(t) && t.size() == 8) {
        d.a = std::atoi(t.substr(0, 4).c_str());
        d.b = std::atoi(t.substr(4, 2).c_str());
        d.c = std::atoi(t.substr(6, 2).c_str());
        d.iso = true; d.valid = true;
        return d;
    }
    int n[3] = {0, 0, 0}; int count = 0; size_t i = 0; size_t firstLen = 0;
    while (i < t.size() && count < 3) {
        if (!std::isdigit(static_cast<unsigned char>(t[i]))) { ++i; continue; }
        size_t j = i;
        while (j < t.size() && std::isdigit(static_cast<unsigned char>(t[j]))) ++j;
        if (count == 0) firstLen = j - i;
        n[count++] = std::atoi(t.substr(i, j - i).c_str());
        i = j;
    }
    if (count != 3) return d;
    d.a = n[0]; d.b = n[1]; d.c = n[2];
    d.iso = firstLen == 4;
    d.valid = true;
    return d;
}

bool Plausible(int y, int m, int d) { return y >= 1900 && y <= 2200 && m >= 1 && m <= 12 && d >= 1 && d <= 31; }

/// Normalises to HHMMSS; "" when unreadable. Accepts 1430, 14:30, 14:30:15, 9:05, 143015.
std::string NormTime(const std::string& raw) {
    std::string t = Trim(raw);
    if (t.empty()) return {};
    if (t.back() == 'Z' || t.back() == 'z') t.pop_back();
    char buf[16];
    if (t.find(':') != std::string::npos) {
        int h = 0, m = 0, s = 0;
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4996)   // numbers only, no string conversions: nothing to overrun
#endif
        int got = std::sscanf(t.c_str(), "%d:%d:%d", &h, &m, &s);
#ifdef _MSC_VER
#pragma warning(pop)
#endif
        if (got < 2 || h < 0 || h > 23 || m < 0 || m > 59 || s < 0 || s > 59) return {};
        std::snprintf(buf, sizeof buf, "%02d%02d%02d", h, m, s);
        return buf;
    }
    if (!AllDigits(t) || t.size() > 6) return {};
    while (t.size() < 4) t.insert(t.begin(), '0');
    if (t.size() == 4) t += "00";
    else if (t.size() == 5) t.insert(t.begin(), '0');
    if (std::atoi(t.substr(0, 2).c_str()) > 23 || std::atoi(t.substr(2, 2).c_str()) > 59 || std::atoi(t.substr(4, 2).c_str()) > 59) return {};
    return t;
}

enum Col { cCall, cDate, cTime, cTimeOff, cDateTime, cFreq, cBand, cMode, cRstS, cRstR, cPower, cChan, cName, cGrid, cCountry, cComment, cQslS, cQslR, cCount };

int ColumnFor(const std::string& k) {
    static const std::map<std::string, int> m = {
        {"dx", cCall}, {"dxcall", cCall}, {"rst", cRstS}, {"sqsl", cQslS}, {"rqsl", cQslR},
        {"call", cCall}, {"callsign", cCall}, {"station", cCall}, {"stationcalled", cCall}, {"worked", cCall}, {"workedcall", cCall}, {"contact", cCall}, {"handle", cCall},
        {"date", cDate}, {"qsodate", cDate}, {"dateon", cDate}, {"logdate", cDate},
        {"time", cTime}, {"timeon", cTime}, {"timeutc", cTime}, {"utc", cTime}, {"qsotime", cTime}, {"timeonutc", cTime}, {"starttime", cTime},
        {"timeoff", cTimeOff}, {"endtime", cTimeOff}, {"timeoffutc", cTimeOff},
        {"datetime", cDateTime}, {"datetimeutc", cDateTime}, {"timestamp", cDateTime}, {"qsodatetime", cDateTime},
        {"freq", cFreq}, {"frequency", cFreq}, {"freqmhz", cFreq}, {"frequencymhz", cFreq}, {"mhz", cFreq}, {"freqkhz", cFreq}, {"frequencykhz", cFreq}, {"khz", cFreq},
        {"band", cBand},
        {"mode", cMode},
        {"rstsent", cRstS}, {"rsts", cRstS}, {"sent", cRstS}, {"rstout", cRstS}, {"rstsentbyme", cRstS},
        {"rstrcvd", cRstR}, {"rstreceived", cRstR}, {"rstrcv", cRstR}, {"rstr", cRstR}, {"received", cRstR}, {"rstin", cRstR}, {"rcvd", cRstR},
        {"power", cPower}, {"powerw", cPower}, {"txpower", cPower}, {"txpowerw", cPower}, {"watts", cPower},
        {"channel", cChan}, {"cbchannel", cChan}, {"ch", cChan}, {"chan", cChan},
        {"name", cName}, {"operator", cName}, {"opname", cName},
        {"grid", cGrid}, {"gridsquare", cGrid}, {"locator", cGrid}, {"maidenhead", cGrid},
        {"country", cCountry}, {"dxcc", cCountry}, {"dxccname", cCountry},
        {"comment", cComment}, {"comments", cComment}, {"notes", cComment}, {"note", cComment}, {"remarks", cComment}, {"location", cComment},
        {"qslsent", cQslS}, {"qslrcvd", cQslR}, {"qslreceived", cQslR}};
    auto it = m.find(k);
    return it == m.end() ? -1 : it->second;
}

} // namespace

double CbChannelMhz(int channel) {
    if (channel < 1 || channel > 40) return 0.0;
    return kCbMhz[static_cast<size_t>(channel - 1)];
}

std::string BandForKhz(double khz) {
    for (const auto& e : kBandEdges)
        if (khz >= e.lo && khz <= e.hi) return e.name;
    return {};
}

std::string ExportCsv(const std::vector<Qso>& qsos) {
    std::string out = "\xEF\xBB\xBF";
    out += "Date,Time UTC,Call,Freq MHz,Band,Mode,RST Sent,RST Rcvd,Power W,CB Channel,Name,Grid,Country,Comment,QSL Sent,QSL Rcvd,Time Off\r\n";
    auto opt = [](const std::optional<std::string>& v) { return v.value_or(std::string()); };
    for (const Qso& q : qsos) {
        std::string date = q.qsoDate;
        if (date.size() == 8) date = date.substr(0, 4) + "-" + date.substr(4, 2) + "-" + date.substr(6, 2);
        auto tm = [](std::string t) {
            while (t.size() < 6) t += "0";
            return t.substr(0, 2) + ":" + t.substr(2, 2) + ":" + t.substr(4, 2);
        };
        char fbuf[32] = "";
        if (q.freqKhz) std::snprintf(fbuf, sizeof fbuf, "%.6f", *q.freqKhz / 1000.0);
        char pbuf[32] = "";
        if (q.txPowerW) std::snprintf(pbuf, sizeof pbuf, "%g", *q.txPowerW);
        const std::string fields[] = {date, tm(q.timeOn), q.call, fbuf, opt(q.band), opt(q.mode), opt(q.rstSent), opt(q.rstRcvd), pbuf,
                                      opt(q.cbChannel), opt(q.name), opt(q.gridSquare), opt(q.dxccName), opt(q.comment), q.qslSent, q.qslRcvd,
                                      q.timeOff ? tm(*q.timeOff) : std::string()};
        for (size_t i = 0; i < std::size(fields); ++i) {
            if (i) out += ',';
            out += CsvField(fields[i]);
        }
        out += "\r\n";
    }
    return out;
}

CsvImportResult ImportCsv(const std::string& csvText) {
    CsvImportResult res;
    std::string text = csvText;
    if (text.size() >= 3 && text.compare(0, 3, "\xEF\xBB\xBF") == 0) text.erase(0, 3);
    auto rows = ParseRows(text, DetectDelimiter(text));
    if (rows.size() < 2) {
        res.problem = "The file needs a header row and at least one log line.";
        return res;
    }

    int col[cCount];
    std::fill(std::begin(col), std::end(col), -1);
    bool freqIsKhz = false, freqIsMhz = false;
    for (size_t i = 0; i < rows[0].size(); ++i) {
        std::string k = Key(rows[0][i]);
        int c = ColumnFor(k);
        if (c >= 0 && col[c] < 0) {
            col[c] = static_cast<int>(i);
            if (c == cFreq) {
                if (k.find("khz") != std::string::npos) freqIsKhz = true;
                if (k.find("mhz") != std::string::npos) freqIsMhz = true;
            }
        }
    }
    if (col[cCall] < 0) {
        // Looser fallback: any header that mentions a call / handle / worked station.
        for (size_t i = 0; i < rows[0].size() && col[cCall] < 0; ++i) {
            std::string k = Key(rows[0][i]);
            if (k.find("call") != std::string::npos || k.find("handle") != std::string::npos || k.find("worked") != std::string::npos ||
                k.find("callsign") != std::string::npos)
                col[cCall] = static_cast<int>(i);
        }
    }
    if (col[cCall] < 0) {
        std::string seen;
        for (size_t i = 0; i < rows[0].size() && i < 12; ++i) seen += (i ? ", " : "") + std::string("\"") + Trim(rows[0][i]) + "\"";
        res.problem = "No Call column found (expected a header such as Call or Callsign). Headers seen: " + seen + ".";
        return res;
    }
    if (col[cDate] < 0 && col[cDateTime] < 0) { res.problem = "No Date column found (expected a header such as Date or QSO Date)."; return res; }

    auto cell = [&](const std::vector<std::string>& r, int c) -> std::string {
        if (c < 0 || static_cast<size_t>(c) >= r.size()) return {};
        return Trim(r[static_cast<size_t>(c)]);
    };
    auto dateText = [&](const std::vector<std::string>& r) {
        std::string d = col[cDate] >= 0 ? cell(r, col[cDate]) : cell(r, col[cDateTime]);
        return d;
    };

    // Decide day-first vs month-first from every date in the file.
    bool sawFirstOver12 = false, sawSecondOver12 = false;
    for (size_t i = 1; i < rows.size(); ++i) {
        DateParts d = SplitDate(dateText(rows[i]));
        if (!d.valid || d.iso) continue;
        if (d.a > 12) sawFirstOver12 = true;
        if (d.b > 12) sawSecondOver12 = true;
    }
    res.dayFirst = !(sawSecondOver12 && !sawFirstOver12);

    for (size_t i = 1; i < rows.size(); ++i) {
        const auto& r = rows[i];
        if (std::all_of(r.begin(), r.end(), [](const std::string& f) { return Trim(f).empty(); })) continue;
        ++res.rowsRead;

        Qso q;
        q.call = Upper(cell(r, col[cCall]));
        DateParts d = SplitDate(dateText(r));
        int y = 0, m = 0, day = 0;
        if (d.valid) {
            if (d.iso) { y = d.a; m = d.b; day = d.c; }
            else if (res.dayFirst) { day = d.a; m = d.b; y = d.c; }
            else { m = d.a; day = d.b; y = d.c; }
            if (y < 100) y += 2000;
        }
        if (q.call.empty() || !d.valid || !Plausible(y, m, day)) { ++res.rowsSkipped; continue; }
        char dbuf[16];
        std::snprintf(dbuf, sizeof dbuf, "%04d%02d%02d", y, m, day);
        q.qsoDate = dbuf;

        // Time: own column, else the tail of a combined date+time cell.
        std::string timeCell = cell(r, col[cTime]);
        if (timeCell.empty()) {
            std::string dt = dateText(r);
            size_t sp = dt.find_first_of(" T");
            if (sp != std::string::npos) timeCell = dt.substr(sp + 1);
        }
        q.timeOn = NormTime(timeCell);
        if (q.timeOn.empty()) q.timeOn = "000000";
        std::string off = NormTime(cell(r, col[cTimeOff]));
        if (!off.empty()) q.timeOff = off;

        double v = 0;
        if (ParseDouble(cell(r, col[cFreq]), v) && v > 0) {
            double khz = freqIsKhz ? v : (freqIsMhz ? v * 1000.0 : (v < 1000.0 ? v * 1000.0 : (v > 1.0e6 ? v / 1000.0 : v)));
            q.freqKhz = khz;
        }
        std::string chan = cell(r, col[cChan]);
        if (!chan.empty()) {
            // "CH 19", "19" -> "19"
            std::string digits;
            for (char c : chan) if (std::isdigit(static_cast<unsigned char>(c))) digits += c;
            q.cbChannel = digits.empty() ? chan : digits;
            if (!q.freqKhz && !digits.empty()) {
                double mhz = CbChannelMhz(std::atoi(digits.c_str()));
                if (mhz > 0) q.freqKhz = mhz * 1000.0;
            }
        }
        std::string band = Upper(cell(r, col[cBand]));
        if (band.empty() && q.freqKhz) band = BandForKhz(*q.freqKhz);
        if (band.empty() && q.cbChannel) band = "11M";
        if (!band.empty()) {
            if (band == "11" || band == "11 M" || band == "CB") band = "11M";
            q.band = band;
        }
        std::string mode = Upper(cell(r, col[cMode]));
        if (!mode.empty()) q.mode = mode;
        auto setOpt = [&](std::optional<std::string>& dst, int c) { std::string s = cell(r, c); if (!s.empty()) dst = s; };
        setOpt(q.rstSent, col[cRstS]);
        setOpt(q.rstRcvd, col[cRstR]);
        setOpt(q.name, col[cName]);
        setOpt(q.gridSquare, col[cGrid]);
        setOpt(q.dxccName, col[cCountry]);
        setOpt(q.comment, col[cComment]);
        if (ParseDouble(cell(r, col[cPower]), v) && v > 0) q.txPowerW = v;
        std::string qs = Upper(cell(r, col[cQslS]));
        // Yes/no flags, or a date (e.g. 2026-11-01) meaning it happened; only N / NO / 0 / FALSE mean no.
        auto flag = [](const std::string& s) { return !(s == "N" || s == "NO" || s == "0" || s == "F" || s == "FALSE"); };
        if (!qs.empty()) q.qslSent = flag(qs) ? "Y" : "N";
        std::string qr = Upper(cell(r, col[cQslR]));
        if (!qr.empty()) q.qslRcvd = flag(qr) ? "Y" : "N";
        res.qsos.push_back(std::move(q));
    }
    if (res.qsos.empty()) res.problem = "No usable log lines (each needs a call and a date).";
    return res;
}

} // namespace hl2::logbook
