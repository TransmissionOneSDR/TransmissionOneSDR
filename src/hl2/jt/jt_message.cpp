#include "hl2/jt/jt_message.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <sstream>
#include <vector>

namespace hl2::jt {

namespace {

constexpr int64_t kNBase = 37LL * 36 * 10 * 27 * 27 * 27;   // 262177560
constexpr int kNGBase = 180 * 180;                            // 32400
constexpr int kCallAlphabetSize = 37;
const char kCallChars[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ ";   // 37 characters, space last
const char kTextChars[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ +-./?";   // 42 characters

int NChar(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'Z') return c - 'A' + 10;
    if (c >= 'a' && c <= 'z') return c - 'a' + 10;
    return 36;
}

std::string Upper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

// packcall: a standard callsign (letter or digit, letter or digit, digit, up to three letters; a one-letter-prefix call is padded with a space in front).
bool PackCall(std::string call, int64_t& ncall) {
    if (call == "CQ") { ncall = kNBase + 1; return true; }
    if (call == "QRZ") { ncall = kNBase + 2; return true; }
    if (call == "DE") { ncall = 267796945LL; return true; }
    if (call.size() > 6 || call.size() < 3) return false;
    call.resize(6, ' ');
    std::string tmp(6, ' ');
    if (call[2] >= '0' && call[2] <= '9') {
        tmp = call;
    } else if (call[1] >= '0' && call[1] <= '9') {
        if (call[5] != ' ') return false;
        tmp = " " + call.substr(0, 5);
    } else {
        return false;
    }
    tmp = Upper(tmp);
    auto isLetter = [](char c) { return c >= 'A' && c <= 'Z'; };
    auto isDigit = [](char c) { return c >= '0' && c <= '9'; };
    const bool ok1 = isLetter(tmp[0]) || tmp[0] == ' ' || isDigit(tmp[0]);
    const bool ok2 = isLetter(tmp[1]) || isDigit(tmp[1]);
    const bool ok3 = isDigit(tmp[2]);
    const bool ok4 = isLetter(tmp[3]) || tmp[3] == ' ';
    const bool ok5 = isLetter(tmp[4]) || tmp[4] == ' ';
    const bool ok6 = isLetter(tmp[5]) || tmp[5] == ' ';
    if (!(ok1 && ok2 && ok3 && ok4 && ok5 && ok6)) return false;
    int64_t n = NChar(tmp[0]);
    n = 36 * n + NChar(tmp[1]);
    n = 10 * n + NChar(tmp[2]);
    n = 27 * n + NChar(tmp[3]) - 10;
    n = 27 * n + NChar(tmp[4]) - 10;
    n = 27 * n + NChar(tmp[5]) - 10;
    ncall = n;
    return true;
}

// unpackcall for the standard range (no prefix or suffix forms): the call text, or nullopt for those other forms.
std::optional<std::string> UnpackCall(int64_t n) {
    if (n >= 262177560LL) return std::nullopt;
    std::string word(6, '.');
    int i = static_cast<int>(n % 27) + 11;
    word[5] = kCallChars[i - 1];
    n /= 27;
    i = static_cast<int>(n % 27) + 11;
    word[4] = kCallChars[i - 1];
    n /= 27;
    i = static_cast<int>(n % 27) + 11;
    word[3] = kCallChars[i - 1];
    n /= 27;
    i = static_cast<int>(n % 10) + 1;
    word[2] = kCallChars[i - 1];
    n /= 10;
    i = static_cast<int>(n % 36) + 1;
    word[1] = kCallChars[i - 1];
    n /= 36;
    i = static_cast<int>(n) + 1;
    if (i < 1 || i > kCallAlphabetSize) return std::nullopt;
    word[0] = kCallChars[i - 1];
    const size_t first = word.find_first_not_of(' ');
    if (first == std::string::npos) return std::nullopt;
    std::string out = word.substr(first);
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

// grid2deg for a 4-character locator with the "mm55" centre WSJT-X appends: west longitude and latitude in degrees (single precision, as WSJT-X computes them).
void GridToDegrees(const std::string& grid4, float& dlong, float& dlat) {
    const int g1 = std::toupper(static_cast<unsigned char>(grid4[0])) - 'A';
    const int g2 = std::toupper(static_cast<unsigned char>(grid4[1])) - 'A';
    const int g3 = grid4[2] - '0';
    const int g4 = grid4[3] - '0';
    const int nlong = 180 - 20 * g1;
    const int n20d = 2 * g3;
    const float xminlong = 5.0f * (('m' - 'a') + 0.5f);
    dlong = static_cast<float>(nlong - n20d) - xminlong / 60.0f;
    const int nlat = -90 + 10 * g2 + g4;
    const float xminlat = 2.5f * (('m' - 'a') + 0.5f);
    dlat = static_cast<float>(nlat) + xminlat / 60.0f;
}

// deg2grid: the four-character locator for a west longitude and latitude.
std::string DegreesToGrid(float dlong, float dlat) {
    if (dlong < -180.0f) dlong += 360.0f;
    if (dlong > 180.0f) dlong -= 360.0f;
    int nlong = static_cast<int>(60.0f * (180.0f - dlong) / 5.0f);
    const int a1 = nlong / 240;
    const int a2 = (nlong - 240 * a1) / 24;
    int nlat = static_cast<int>(60.0f * (dlat + 90.0f) / 2.5f);
    const int b1 = nlat / 240;
    const int b2 = (nlat - 240 * b1) / 24;
    std::string g(4, ' ');
    g[0] = static_cast<char>('A' + a1);
    g[1] = static_cast<char>('A' + b1);
    g[2] = static_cast<char>('0' + a2);
    g[3] = static_cast<char>('0' + b2);
    return g;
}

bool ParseInt(const std::string& s, int& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    const long v = std::strtol(s.c_str(), &end, 10);
    if (end == s.c_str() || *end != '\0') return false;
    out = static_cast<int>(v);
    return true;
}

// packgrid: a four-character locator, a report (-30..-01, R-30..R-01, or a power in dB -50..49), RO, RRR, 73, or blank. nullopt = not a grid field.
std::optional<int> PackGrid(std::string grid) {
    grid.resize(4, ' ');
    if (grid == "    ") return kNGBase + 1;
    int n = 0;
    if (grid[0] == '-') {
        if (ParseInt(grid.substr(1, 2), n) && n >= 1 && n <= 30) return kNGBase + 1 + n;
    } else if (grid[0] == 'R' && grid[1] == '-') {
        if (ParseInt(grid.substr(2, 2), n) && n >= 1 && n <= 30) return kNGBase + 31 + n;
    } else if (grid == "RO  ") {
        return kNGBase + 62;
    } else if (grid == "RRR ") {
        return kNGBase + 63;
    } else if (grid == "73  ") {
        return kNGBase + 64;
    }
    // A signal report such as +05 or R+05 is carried as the pseudo locator KAnn / LAnn.
    std::string trimmed = grid;
    while (!trimmed.empty() && trimmed.back() == ' ') trimmed.pop_back();
    const bool reply = !trimmed.empty() && trimmed[0] == 'R';
    int report = 99;
    if (!ParseInt(trimmed, report)) {
        if (!(reply && trimmed.size() > 1 && ParseInt(trimmed.substr(1), report))) report = 99;
    }
    if (report >= -50 && report <= 49) {
        char buf[8];
        std::snprintf(buf, sizeof buf, "%s%02d", reply ? "LA" : "KA", report + 50);
        grid = buf;
    }
    if (grid[0] < 'A' || grid[0] > 'R' || grid[1] < 'A' || grid[1] > 'R' || grid[2] < '0' || grid[2] > '9' || grid[3] < '0' || grid[3] > '9') return std::nullopt;
    float dlong = 0.0f, dlat = 0.0f;
    GridToDegrees(grid, dlong, dlat);
    const int longi = static_cast<int>(dlong);
    const int lat = static_cast<int>(dlat + 90.0f);
    return ((longi + 180) / 2) * 180 + lat;
}

std::string UnpackGrid(int ng) {
    if (ng < 32400) {
        const float dlat = static_cast<float>(ng % 180 - 90);
        const float dlong = static_cast<float>((ng / 180) * 2 - 180 + 2);
        std::string grid = DegreesToGrid(dlong, dlat);
        if (grid.compare(0, 2, "KA") == 0) {
            const int n = std::atoi(grid.substr(2, 2).c_str()) - 50;
            char buf[8];
            std::snprintf(buf, sizeof buf, "%+03d", n);
            return buf;
        }
        if (grid.compare(0, 2, "LA") == 0) {
            const int n = std::atoi(grid.substr(2, 2).c_str()) - 50;
            char buf[8];
            std::snprintf(buf, sizeof buf, "R%+03d", n);
            return buf;
        }
        return grid;
    }
    const int n = ng - kNGBase - 1;
    char buf[8];
    if (n >= 1 && n <= 30) {
        std::snprintf(buf, sizeof buf, "-%02d", n);
        return buf;
    }
    if (n >= 31 && n <= 60) {
        std::snprintf(buf, sizeof buf, "R-%02d", n - 30);
        return buf;
    }
    if (n == 61) return "RO";
    if (n == 62) return "RRR";
    if (n == 63) return "73";
    return "";
}

// packtext: up to 13 free-text characters in 71 bits; nc1 and nc2 each take one of the extra bits (the 15-bit third word holds the rest).
void PackText(const std::string& text, int64_t& nc1, int64_t& nc2, int& nc3) {
    std::string msg = text;
    msg.resize(13, ' ');
    auto code = [&](char c) {
        const char* p = std::find(std::begin(kTextChars), std::end(kTextChars) - 1, c);
        const int j = static_cast<int>(p - kTextChars);
        return j >= 42 ? 36 : j;   // anything else becomes a space
    };
    int64_t a = 0, b = 0, c3 = 0;
    for (int i = 0; i < 5; ++i) a = 42 * a + code(msg[static_cast<size_t>(i)]);
    for (int i = 5; i < 10; ++i) b = 42 * b + code(msg[static_cast<size_t>(i)]);
    for (int i = 10; i < 13; ++i) c3 = 42 * c3 + code(msg[static_cast<size_t>(i)]);
    a += a;
    if (c3 & 32768) a += 1;
    b += b;
    if (c3 & 65536) b += 1;
    nc1 = a;
    nc2 = b;
    nc3 = static_cast<int>(c3 & 32767);
}

std::string UnpackText(int64_t nc1, int64_t nc2, int nc3a) {
    int64_t c3 = nc3a & 32767;
    if (nc1 & 1) c3 += 32768;
    nc1 /= 2;
    if (nc2 & 1) c3 += 65536;
    nc2 /= 2;
    std::string msg(13, ' ');
    for (int i = 4; i >= 0; --i) {
        msg[static_cast<size_t>(i)] = kTextChars[nc1 % 42];
        nc1 /= 42;
    }
    for (int i = 9; i >= 5; --i) {
        msg[static_cast<size_t>(i)] = kTextChars[nc2 % 42];
        nc2 /= 42;
    }
    for (int i = 12; i >= 10; --i) {
        msg[static_cast<size_t>(i)] = kTextChars[c3 % 42];
        c3 /= 42;
    }
    while (!msg.empty() && msg.back() == ' ') msg.pop_back();
    return msg;
}

MessageWords ToWords(int64_t nc1, int64_t nc2, int ng) {
    MessageWords d{};
    d[0] = static_cast<uint8_t>((nc1 >> 22) & 63);
    d[1] = static_cast<uint8_t>((nc1 >> 16) & 63);
    d[2] = static_cast<uint8_t>((nc1 >> 10) & 63);
    d[3] = static_cast<uint8_t>((nc1 >> 4) & 63);
    d[4] = static_cast<uint8_t>(4 * (nc1 & 15) + ((nc2 >> 26) & 3));
    d[5] = static_cast<uint8_t>((nc2 >> 20) & 63);
    d[6] = static_cast<uint8_t>((nc2 >> 14) & 63);
    d[7] = static_cast<uint8_t>((nc2 >> 8) & 63);
    d[8] = static_cast<uint8_t>((nc2 >> 2) & 63);
    d[9] = static_cast<uint8_t>(16 * (nc2 & 3) + ((ng >> 12) & 15));
    d[10] = static_cast<uint8_t>((ng >> 6) & 63);
    d[11] = static_cast<uint8_t>(ng & 63);
    return d;
}

std::vector<std::string> Words(const std::string& s) {
    std::vector<std::string> out;
    std::istringstream in(s);
    std::string w;
    while (in >> w) out.push_back(w);
    return out;
}

} // namespace

std::optional<MessageWords> PackMessage(const std::string& text) {
    std::string msg = Upper(text);
    std::vector<std::string> w = Words(msg);
    if (w.empty()) return std::nullopt;
    // WSJT-X's tricks for the shortened CQ forms: "CQ DX CALL" travels as the callsign "CQ9DX", "CQ AB CALL" as "E9AB".
    if (w.size() >= 3 && w[0] == "CQ" && w[1] == "DX") {
        w.erase(w.begin(), w.begin() + 2);
        w.insert(w.begin(), "CQ9DX");
    } else if (w.size() >= 3 && w[0] == "CQ" && w[1].size() == 2 && std::isalpha(static_cast<unsigned char>(w[1][0])) && std::isalpha(static_cast<unsigned char>(w[1][1]))) {
        const std::string letters = w[1];
        w.erase(w.begin(), w.begin() + 2);
        w.insert(w.begin(), "E9" + letters);
    }
    // A standard message: first word a call or CQ / QRZ / DE, second a call, an optional third that fits the grid field (a trailing OOO is dropped).
    bool standard = (w.size() == 2 || w.size() == 3) && w[0].size() <= 6 && w[1].size() <= 6;
    if (standard && w.size() == 3 && w[2] == "OOO") w.pop_back();
    int64_t nc1 = 0, nc2 = 0;
    if (standard && w.size() >= 2 && PackCall(w[0], nc1) && PackCall(w[1], nc2)) {
        const std::string third = w.size() == 3 ? w[2] : std::string();
        const auto packed = PackGrid(third);
        if (packed && third.size() <= 4) return ToWords(nc1, nc2, *packed);
    }
    // Everything else is free text of up to 13 characters.
    std::string joined;
    for (size_t i = 0; i < Words(msg).size(); ++i) joined += (i ? " " : "") + Words(msg)[i];
    if (joined.size() > 13) return std::nullopt;
    for (char c : joined) {
        if (std::find(std::begin(kTextChars), std::end(kTextChars) - 1, c) == std::end(kTextChars) - 1) return std::nullopt;
    }
    int nc3 = 0;
    PackText(joined, nc1, nc2, nc3);
    return ToWords(nc1, nc2, nc3 + 32768);
}

std::string UnpackMessage(const MessageWords& d) {
    const int64_t nc1 = (static_cast<int64_t>(d[0]) << 22) + (static_cast<int64_t>(d[1]) << 16) + (static_cast<int64_t>(d[2]) << 10) + (static_cast<int64_t>(d[3]) << 4) + ((d[4] >> 2) & 15);
    const int64_t nc2 = (static_cast<int64_t>(d[4] & 3) << 26) + (static_cast<int64_t>(d[5]) << 20) + (static_cast<int64_t>(d[6]) << 14) + (static_cast<int64_t>(d[7]) << 8) +
                        (static_cast<int64_t>(d[8]) << 2) + ((d[9] >> 4) & 3);
    const int ng = ((d[9] & 15) << 12) + (d[10] << 6) + d[11];
    if (ng >= 32768) return UnpackText(nc1, nc2, ng);
    std::string c1;
    if (nc1 == kNBase + 1) {
        c1 = "CQ";
    } else if (nc1 == kNBase + 2) {
        c1 = "QRZ";
    } else if (nc1 == 267796945LL) {
        c1 = "DE";
    } else if (nc1 >= kNBase + 3 && nc1 <= kNBase + 3 + 999) {
        char buf[8];
        std::snprintf(buf, sizeof buf, "CQ %03d", static_cast<int>(nc1 - kNBase - 3));
        c1 = buf;
    } else {
        const auto call = UnpackCall(nc1);
        if (!call) return "";
        c1 = *call;
    }
    const auto c2 = UnpackCall(nc2);
    if (!c2) return "";
    const std::string grid = UnpackGrid(ng);
    std::string msg = c1 + " " + *c2;
    if (!grid.empty()) msg += " " + grid;
    // The shortened CQ forms come back as they were typed.
    if (msg.compare(0, 6, "CQ9DX ") == 0) msg = "CQ DX " + msg.substr(6);
    if (msg.size() > 5 && msg.compare(0, 2, "E9") == 0 && msg[2] >= 'A' && msg[2] <= 'Z' && msg[3] >= 'A' && msg[3] <= 'Z' && msg[4] == ' ') msg = "CQ " + msg.substr(2);
    return msg;
}

} // namespace hl2::jt
