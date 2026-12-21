#include "hl2/cat/rigctl.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>

namespace hl2::cat {

namespace {

constexpr size_t kMaxLine = 4096;

// Hamlib error codes (rig_errcode_e), as the RPRT reply carries them.
constexpr int kErrInvalid = -1;
constexpr int kErrNotImplemented = -4;
constexpr int kErrRejected = -9;
constexpr int kErrNotAvailable = -11;

std::string Rprt(int code) { return "RPRT " + std::to_string(code) + "\n"; }

std::vector<std::string> Split(std::string_view line) {
    std::vector<std::string> out;
    size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && (line[i] == ' ' || line[i] == '\t')) ++i;
        size_t start = i;
        while (i < line.size() && line[i] != ' ' && line[i] != '\t') ++i;
        if (i > start) out.emplace_back(line.substr(start, i - start));
    }
    return out;
}

bool ParseNumber(const std::string& text, double& value) {
    if (text.empty()) return false;
    char* end = nullptr;
    value = std::strtod(text.c_str(), &end);
    return end && *end == '\0' && std::isfinite(value);
}

std::string Fixed6(double value) {
    char buffer[48];
    std::snprintf(buffer, sizeof(buffer), "%.6f", value);
    return buffer;
}

/// The long "\get_freq" style names mapped to their one letter command (those that have one).
char ShortCommand(const std::string& longName) {
    static const std::map<std::string, char> kNames = {
        {"get_freq", 'f'},      {"set_freq", 'F'},      {"get_mode", 'm'},        {"set_mode", 'M'},
        {"get_ptt", 't'},       {"set_ptt", 'T'},       {"get_vfo", 'v'},         {"set_vfo", 'V'},
        {"get_split_vfo", 's'}, {"set_split_vfo", 'S'}, {"get_split_freq", 'i'},  {"set_split_freq", 'I'},
        {"get_level", 'l'},     {"set_level", 'L'},     {"get_rit", 'j'},         {"set_rit", 'J'},
        {"quit", 'q'},
    };
    const auto it = kNames.find(longName);
    return it == kNames.end() ? '\0' : it->second;
}

/// The long name of a one letter command, for the extended response mode's first line ("" if there is none).
std::string LongName(char cmd) {
    switch (cmd) {
    case 'f': return "get_freq";
    case 'F': return "set_freq";
    case 'm': return "get_mode";
    case 'M': return "set_mode";
    case 't': return "get_ptt";
    case 'T': return "set_ptt";
    case 'v': return "get_vfo";
    case 'V': return "set_vfo";
    case 's': return "get_split_vfo";
    case 'S': return "set_split_vfo";
    case 'i': return "get_split_freq";
    case 'I': return "set_split_freq";
    case 'l': return "get_level";
    case 'L': return "set_level";
    case 'j': return "get_rit";
    case 'J': return "set_rit";
    default: return "";
    }
}

int PassbandFor(int kenwoodCode) {
    switch (kenwoodCode) {
    case 3: case 7: return 500;   // CW, CW-R
    case 4: return 15000;         // FM
    case 5: return 6000;          // AM
    case 6: case 9: return 3000;  // data (PKTLSB / PKTUSB)
    default: return 2400;         // LSB / USB
    }
}

} // namespace

bool LooksLikeWebRequest(std::string_view firstBytes) {
    for (const std::string_view method : {"GET ", "POST ", "HEAD ", "PUT ", "OPTIONS ", "DELETE ", "PATCH ", "CONNECT "})
        if (firstBytes.starts_with(method)) return true;
    return false;
}

std::string RigctlParser::ModeName(int kenwoodCode) {
    switch (kenwoodCode) {
    case 1: return "LSB";
    case 2: return "USB";
    case 3: return "CW";
    case 4: return "FM";
    case 5: return "AM";
    case 6: return "PKTLSB";
    case 7: return "CWR";
    case 9: return "PKTUSB";
    default: return "";
    }
}

int RigctlParser::ModeCodeFromName(std::string_view name) {
    std::string upper(name);
    std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    static const std::map<std::string, int> kModes = {
        {"LSB", 1}, {"USB", 2}, {"CW", 3},    {"FM", 4},     {"FMN", 4},     {"WFM", 4},  {"PKTFM", 4},
        {"AM", 5},  {"RTTY", 6}, {"PKTLSB", 6}, {"CWR", 7}, {"RTTYR", 9}, {"PKTUSB", 9},
    };
    const auto it = kModes.find(upper);
    return it == kModes.end() ? 0 : it->second;
}

void RigctlParser::Reset() {
    _buffer.clear();
    _chkVfoDone = false;
    _closeRequested = false;
}

std::vector<std::string> RigctlParser::Feed(std::string_view bytes) {
    std::vector<std::string> replies;
    _buffer.append(bytes);
    size_t newline;
    while ((newline = _buffer.find('\n')) != std::string::npos) {
        std::string line = _buffer.substr(0, newline);
        _buffer.erase(0, newline + 1);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string reply = Execute(line);
        if (!reply.empty()) replies.push_back(reply);
        if (_closeRequested) {
            _buffer.clear();
            break;
        }
    }
    if (_buffer.size() > kMaxLine) _buffer.clear(); // a runaway line without a newline can never grow the buffer without bound
    return replies;
}

std::string RigctlParser::Execute(std::string_view line) {
    // Extended response mode: a leading '+' (lines) or ';' '|' ',' (that character between the fields) asks for the long form
    // "get_freq:" / "Frequency: 14074000" / "RPRT 0".
    if (!line.empty() && (line[0] == '+' || line[0] == ';' || line[0] == '|' || line[0] == ',')) {
        const char separator = line[0] == '+' ? '\n' : line[0];
        return ExecuteExtended(line.substr(1), separator);
    }
    return ExecutePlain(line);
}

std::string RigctlParser::ExecuteExtended(std::string_view line, char separator) {
    const std::vector<std::string> tokens = Split(line);
    if (tokens.empty()) return {};

    // Same command resolution as ExecutePlain: a one letter command or a "\long_name".
    char cmd = '\0';
    if (tokens[0][0] == '\\') {
        cmd = ShortCommand(tokens[0].substr(1));
    } else if (tokens[0].size() == 1) {
        cmd = tokens[0][0];
    }
    const std::string longName = LongName(cmd);
    if (longName.empty()) return ExecutePlain(line); // \dump_state, \chk_vfo, unknown: nothing to label

    // The labels of a get command's value lines, in order (Hamlib's own wording).
    static const std::map<char, std::vector<std::string>> kLabels = {
        {'f', {"Frequency"}}, {'m', {"Mode", "Passband"}}, {'t', {"PTT"}},       {'v', {"VFO"}},
        {'s', {"Split", "TX VFO"}}, {'i', {"TX Frequency"}}, {'l', {"Level Value"}}, {'j', {"RIT"}},
    };

    const std::string plain = ExecutePlain(line);
    std::string echo = longName + ":";
    for (size_t i = 1; i < tokens.size(); ++i) echo += " " + tokens[i];

    std::vector<std::string> out{echo};
    std::vector<std::string> values;
    size_t start = 0;
    while (start < plain.size()) {
        size_t end = plain.find('\n', start);
        if (end == std::string::npos) end = plain.size();
        values.push_back(plain.substr(start, end - start));
        start = end + 1;
    }
    const auto labels = kLabels.find(cmd);
    const bool isError = !values.empty() && values.back().rfind("RPRT", 0) == 0;
    if (isError) {
        out.push_back(values.back());
    } else if (labels != kLabels.end()) {
        for (size_t i = 0; i < values.size(); ++i)
            out.push_back((i < labels->second.size() ? labels->second[i] : std::string("Value")) + ": " + values[i]);
        out.push_back("RPRT 0");
    } else {
        for (const std::string& value : values) out.push_back(value);
        if (values.empty()) out.push_back("RPRT 0");
    }

    std::string reply;
    for (const std::string& piece : out) reply += piece + separator;
    if (separator != '\n') reply.back() = '\n';
    return reply;
}

std::string RigctlParser::ExecutePlain(std::string_view line) {
    const std::vector<std::string> tokens = Split(line);
    if (tokens.empty()) return {};

    std::string name = tokens[0];
    char cmd = '\0';
    if (name[0] == '\\') {
        name.erase(0, 1);
        cmd = ShortCommand(name);
        if (cmd == '\0') {
            if (name == "chk_vfo") {
                _chkVfoDone = true;
                return "0\n"; // 0: commands take no VFO argument
            }
            if (name == "dump_state") return DumpState();
            if (name == "get_powerstat") return std::string(_host.PowerOn() ? "1\n" : "0\n");
            if (name == "set_powerstat") return Rprt(0);
            if (name == "get_info") return "Transmission One SDR\n";
            return Rprt(kErrNotImplemented);
        }
    } else {
        cmd = name[0];
        if (name.size() > 1) return Rprt(kErrNotImplemented); // not a one letter command
    }

    const auto arg = [&tokens](size_t index) -> const std::string& {
        static const std::string empty;
        return index < tokens.size() ? tokens[index] : empty;
    };

    switch (cmd) {
    case 'f': return std::to_string(std::llround(_host.VfoAHz())) + "\n";
    case 'F': {
        double hz = 0.0;
        if (!ParseNumber(arg(1), hz) || hz <= 0.0) return Rprt(kErrInvalid);
        return Rprt(_host.SetVfoAHz(std::round(hz)) ? 0 : kErrRejected);
    }
    case 'm': {
        const int code = _host.ModeCode();
        const std::string modeName = ModeName(code);
        if (modeName.empty()) return Rprt(kErrNotAvailable);
        return modeName + "\n" + std::to_string(PassbandFor(code)) + "\n";
    }
    case 'M': {
        const int code = ModeCodeFromName(arg(1));
        if (code == 0) return Rprt(kErrInvalid);
        return Rprt(_host.SetModeCode(code) ? 0 : kErrRejected);
    }
    case 't': return std::string(_host.Transmitting() ? "1\n" : "0\n");
    case 'T': {
        double value = 0.0;
        if (!ParseNumber(arg(1), value)) return Rprt(kErrInvalid);
        return Rprt(_host.RequestPtt(value != 0.0, _port) ? 0 : kErrRejected); // TX goes through the "Allow CAT PTT" gate
    }
    case 'v': return "VFOA\n";
    case 'V': {
        const std::string& vfo = arg(1);
        return Rprt((vfo == "VFOA" || vfo == "currVFO" || vfo == "Main") ? 0 : kErrNotAvailable);
    }
    case 's': return _host.Split() ? "1\nVFOB\n" : "0\nVFOA\n";
    case 'S': {
        double value = 0.0;
        if (!ParseNumber(arg(1), value)) return Rprt(kErrInvalid);
        return Rprt(_host.SetSplit(value != 0.0) ? 0 : kErrRejected);
    }
    case 'i': return std::to_string(std::llround(_host.VfoBHz())) + "\n";
    case 'I': {
        double hz = 0.0;
        if (!ParseNumber(arg(1), hz) || hz <= 0.0) return Rprt(kErrInvalid);
        return Rprt(_host.SetVfoBHz(std::round(hz)) ? 0 : kErrRejected);
    }
    case 'l': {
        const std::string& level = arg(1);
        if (level == "STRENGTH") {
            // Kenwood units 0..30 (15 = S9) to dB relative to S9: S0 is -54 dB, above S9 4 dB per unit (30 = +60).
            const int units = std::clamp(_host.SMeter(), 0, 30);
            const double db = units <= 15 ? (units - 15) * 3.6 : (units - 15) * 4.0;
            return std::to_string(std::llround(db)) + "\n";
        }
        if (level == "AF") return Fixed6(_host.AfGainPercent() / 100.0) + "\n";
        if (level == "RFPOWER") return Fixed6(_host.TxPowerPercent() / 100.0) + "\n";
        return Rprt(kErrNotAvailable);
    }
    case 'L': {
        if (arg(1) != "AF") return Rprt(kErrNotAvailable);
        double value = 0.0;
        if (!ParseNumber(arg(2), value)) return Rprt(kErrInvalid);
        _host.SetAfGainPercent(static_cast<int>(std::lround(std::clamp(value, 0.0, 1.0) * 100.0)));
        return Rprt(0);
    }
    case 'j': return std::to_string(_host.RitOn() ? _host.RitHz() : 0) + "\n";
    case 'J': {
        double hz = 0.0;
        if (!ParseNumber(arg(1), hz)) return Rprt(kErrInvalid);
        const int offset = static_cast<int>(std::lround(std::clamp(hz, -99999.0, 99999.0)));
        if (offset == 0) {
            _host.ClearRitHz();
            return Rprt(_host.SetRitOn(false) ? 0 : kErrRejected);
        }
        if (!_host.SetRitOn(true)) return Rprt(kErrRejected);
        _host.ClearRitHz();
        _host.AddRitHz(offset);
        return Rprt(0);
    }
    case 'q':
    case 'Q':
        _closeRequested = true;
        return {};
    default: return Rprt(kErrNotImplemented);
    }
}

std::string RigctlParser::DumpState() const {
    // Same line order as Hamlib's own rigctld dump_state (protocol version 1); a client reads it at connect time, so the
    // order matters more than the values.
    std::string s;
    s += "1\n";                                  // protocol version
    s += "1\n";                                  // rig model (1 = dummy, the client only logs it)
    s += "0\n";                                  // ITU region (deprecated)
    // RX ranges: start end modes low_power high_power vfo antenna.
    s += "100000 60000000 0x3fffffff -1 -1 0x3 0x1\n";
    s += "0 0 0 0 0 0 0\n";
    // TX ranges: the amateur bands the Hermes Lite 2 transmits on.
    static const char* const kTx[][2] = {{"1800000", "2000000"},   {"3500000", "4000000"},   {"5300000", "5410000"},
                                         {"7000000", "7300000"},   {"10100000", "10150000"}, {"14000000", "14350000"},
                                         {"18068000", "18168000"}, {"21000000", "21450000"}, {"24890000", "24990000"},
                                         {"28000000", "29700000"}, {"50000000", "54000000"}};
    for (const auto& band : kTx) s += std::string(band[0]) + " " + band[1] + " 0x3fffffff 0 5000 0x3 0x1\n";
    s += "0 0 0 0 0 0 0\n";
    s += "0x3fffffff 1\n0 0\n";                  // tuning steps
    s += "0x3fffffff 2400\n0 0\n";               // filters
    s += "9999\n9999\n0\n";                      // max RIT, max XIT, max IF shift
    s += "0\n";                                  // announces
    s += "0\n0\n";                               // preamp list, attenuator list (none)
    s += "0x0\n0x0\n";                           // has_get_func, has_set_func
    s += "0x40001008\n0x8\n";                    // has_get_level (STRENGTH, RFPOWER, AF), has_set_level (AF)
    s += "0x0\n0x0\n";                           // has_get_parm, has_set_parm
    if (_chkVfoDone) {                           // protocol 1 key=value block, sent only to a client that sent \chk_vfo
        s += "vfo_ops=0x0\nptt_type=0x1\ntargetable_vfo=0x0\nhas_set_vfo=1\nhas_get_vfo=1\nhas_set_freq=1\nhas_get_freq=1\n"
             "has_set_conf=0\nhas_get_conf=0\nhas_power2mW=0\nhas_mW2power=0\nhas_get_ant=0\nhas_set_ant=0\ntimeout=1000\n"
             "rig_model=1\nhamlib_version=Hamlib 4.5.5\ndone\n";
    }
    return s;
}

} // namespace hl2::cat
