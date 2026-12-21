#include "hl2/cat/kenwood_cat.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace hl2::cat {

namespace {

constexpr const char* kError = "?;";
constexpr size_t kMaxBuffered = 256;

bool AllDigits(std::string_view s) {
    return !s.empty() && std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
}

std::string PadLeft(long long value, int width) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%0*lld", width, value);
    return buf;
}

} // namespace

std::string KenwoodCatParser::Freq11(double hz) {
    return PadLeft(std::llround(std::max(0.0, hz)), 11);
}

int KenwoodCatParser::SMeterFromDbm(double dbm) {
    // Reference SM conversion: clamp to -140..-10 dBm, S-units = (dBm + 127) / 6; up to S9 scale by 1.6667 (S9 = 15), above that
    // 15 + (dBm + 73) (S9 = -73 dBm).
    const double num = std::clamp(dbm, -140.0, -10.0);
    double sx = (num + 127.0) / 6.0;
    if (sx < 0.0) sx = 0.0;
    int sm;
    if (sx <= 9.0) {
        sm = std::abs(static_cast<int>(sx * 1.6667));
    } else {
        sm = 15 + static_cast<int>(num + 73.0);
    }
    return std::clamp(sm, 0, 30);
}

std::string KenwoodCatParser::StepField(double stepHz) {
    // The reference implementation's own Step2String binary table, indexed by its tuning-step list.
    static constexpr std::array<double, 26> kStepsHz = {1,     2,     10,     25,     50,     100,    250,   500,   1000,
                                                         2000,  2500,  5000,   6250,   9000,   10000,  12500, 15000, 20000,
                                                         25000, 30000, 50000,  100000, 250000, 500000, 1e6,   1e7};
    static constexpr std::array<const char*, 26> kFields = {
        "0000", "0000", "0001", "0001", "1000", "0010", "1001", "1010", "0011", "0011", "0011", "1011", "0011",
        "1100", "0100", "0100", "0100", "0100", "0100", "0100", "0100", "0101", "1101", "1110", "0110", "0111"};
    size_t best = 0;
    double bestDiff = std::abs(kStepsHz[0] - stepHz);
    for (size_t i = 1; i < kStepsHz.size(); i++) {
        const double d = std::abs(kStepsHz[i] - stepHz);
        if (d < bestDiff) {
            bestDiff = d;
            best = i;
        }
    }
    return kFields[best];
}

std::string KenwoodCatParser::Status() {
    // IF reply, 35 characters after "IF" - the layout the reference implementation's own IF() builds.
    std::string s = "IF";
    s += Freq11(_host.VfoAHz());        // 11  frequency
    s += StepField(_host.TuneStepHz()); // 4   tuning step
    const int rit = _host.RitOn() ? _host.RitHz() : 0;
    s += (rit < 0 ? "-" : "+") + PadLeft(std::abs(rit), 5); // 6   RIT/XIT offset
    s += _host.RitOn() ? "1" : "0";                         // 1   RIT on
    s += "0";                                               // 1   XIT on (no XIT)
    s += "000";                                             // 3   memory channel
    s += _host.Transmitting() ? "1" : "0";                  // 1   TX/RX
    const int mode = _host.ModeCode();
    s += std::to_string(mode > 0 ? mode : 2); // 1   mode
    s += "0";                                 // 1   FR/FT
    s += "0";                                 // 1   scan
    s += _host.Split() ? "1" : "0";           // 1   split
    s += "0000";                              // 4   tone
    s += ";";
    return s;
}

std::string KenwoodCatParser::Execute(std::string_view cmd) {
    if (cmd.size() < 2) return kError;
    std::string name(cmd.substr(0, 2));
    for (char& c : name) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    const std::string_view arg = cmd.substr(2);
    const bool isRead = arg.empty();

    if (name == "ID") {
        return isRead ? "ID" + PadLeft(_rigId, 3) + ";" : kError;
    }
    if (name == "FA" || name == "FB") {
        const bool a = name == "FA";
        if (isRead) return name + Freq11(a ? _host.VfoAHz() : _host.VfoBHz()) + ";";
        if (arg.size() != 11 || !AllDigits(arg)) return kError;
        const double hz = std::stod(std::string(arg));
        return (a ? _host.SetVfoAHz(hz) : _host.SetVfoBHz(hz)) ? "" : kError;
    }
    if (name == "FR") { // receive VFO select - RX1 is always VFO A here, so accept and report A
        if (isRead) return "FR0;";
        return (arg.size() == 1 && AllDigits(arg)) ? "" : kError;
    }
    if (name == "FT") { // transmit VFO select: FT1 = transmit on VFO B = split on, FT0 = split off
        if (isRead) return std::string("FT") + (_host.Split() ? "1" : "0") + ";";
        if (arg != "0" && arg != "1") return kError;
        return _host.SetSplit(arg == "1") ? "" : kError;
    }
    if (name == "RT") { // RIT on/off
        if (isRead) return std::string("RT") + (_host.RitOn() ? "1" : "0") + ";";
        if (arg != "0" && arg != "1") return kError;
        return _host.SetRitOn(arg == "1") ? "" : kError;
    }
    if (name == "RC") { // clear the RIT offset
        if (!isRead) return kError;
        _host.ClearRitHz();
        return "";
    }
    if (name == "RU" || name == "RD") { // RIT up / down one 10 Hz step (reference behavior)
        if (!isRead) return kError;
        _host.AddRitHz(name == "RU" ? 10 : -10);
        return "";
    }
    if (name == "AG") { // AF gain, main receiver: AG0nnn; nnn = 0..255 (reference scales 255:100)
        if (isRead || arg == "0") return "AG0" + PadLeft((std::clamp(_host.AfGainPercent(), 0, 100) * 255 + 50) / 100, 3) + ";";
        if (arg.size() != 4 || arg[0] != '0' || !AllDigits(arg)) return kError;
        const int raw = std::stoi(std::string(arg.substr(1)));
        if (raw > 255) return kError;
        _host.SetAfGainPercent((raw * 100 + 127) / 255); // integer rounding, exact at both ends
        return "";
    }
    if (name == "PC") { // TX power (drive) - read only here
        return isRead ? "PC" + PadLeft(_host.TxPowerPercent(), 3) + ";" : kError;
    }
    if (name == "IF") return isRead ? Status() : kError;
    if (name == "MD") {
        if (isRead) {
            const int mode = _host.ModeCode();
            return std::string("MD") + std::to_string(mode > 0 ? mode : 2) + ";";
        }
        if (arg.size() != 1 || !AllDigits(arg) || arg[0] == '0') return kError;
        return _host.SetModeCode(arg[0] - '0') ? "" : kError;
    }
    if (name == "SM") { // S-meter, main receiver (0 or 2)
        if (arg == "0" || arg == "2") return "SM" + PadLeft(_host.SMeter(), 5) + ";";
        return kError;
    }
    if (name == "AI") { // auto-information: never pushed unprompted, so it always reads 0
        if (isRead) return "AI0;";
        return (arg.size() == 1 && AllDigits(arg)) ? "" : kError;
    }
    if (name == "PS") { // power status
        if (isRead) return std::string("PS") + (_host.PowerOn() ? "1" : "0") + ";";
        return (arg.size() == 1 && AllDigits(arg)) ? "" : kError;
    }
    if (name == "TQ") { // transmit status
        return isRead ? std::string("TQ") + (_host.Transmitting() ? "1" : "0") + ";" : kError;
    }
    if (name == "RX") { // "go to receive" is always safe; the host un-keys a CAT transmission if there is one
        if (!(isRead || (arg.size() == 1 && AllDigits(arg)))) return kError;
        (void)_host.RequestPtt(false, _port);
        return "";
    }
    if (name == "TX") { // TX; / TX0; (main receiver). Refused ("?;") unless the app's CAT PTT gate lets it through.
        if (!(isRead || arg == "0")) return kError; // TX1/TX2 (sub receiver) are not supported
        return _host.RequestPtt(true, _port) ? "" : kError;
    }
    if (name == "GT") { // AGC constant: the reference's own GT wraps ZZGT (raw AGCMode 0..5), padded to 3 digits
        if (isRead) return "GT" + PadLeft(_host.AgcModeCode(), 3) + ";";
        if (arg.size() != 3 || !AllDigits(arg)) return kError;
        const int code = std::stoi(std::string(arg));
        if (code < 0 || code > 5) return kError;
        return _host.SetAgcModeCode(code) ? "" : kError;
    }
    if (name == "NB") { // noise blanker 1, main receiver (the reference's own NB wraps ZZNA)
        if (isRead) return std::string("NB") + (_host.NoiseBlanker1On() ? "1" : "0") + ";";
        if (arg != "0" && arg != "1") return kError;
        return _host.SetNoiseBlanker1On(arg == "1") ? "" : kError;
    }
    if (name == "UP" || name == "DN") {
        if (!isRead) return kError;
        _host.StepVfoA(name == "UP" ? 1 : -1);
        return "";
    }
    // Everything else is not supported.
    return kError;
}

std::vector<std::string> KenwoodCatParser::Feed(std::string_view bytes) {
    std::vector<std::string> replies;
    _buffer.append(bytes);
    size_t start = 0;
    for (size_t semi; (semi = _buffer.find(';', start)) != std::string::npos; start = semi + 1) {
        std::string_view cmd(_buffer.data() + start, semi - start);
        // Clients often send CR/LF or spaces between commands.
        while (!cmd.empty() && std::isspace(static_cast<unsigned char>(cmd.front()))) cmd.remove_prefix(1);
        while (!cmd.empty() && std::isspace(static_cast<unsigned char>(cmd.back()))) cmd.remove_suffix(1);
        if (cmd.empty()) continue;
        std::string reply = Execute(cmd);
        if (!reply.empty()) replies.push_back(std::move(reply));
    }
    _buffer.erase(0, start);
    if (_buffer.size() > kMaxBuffered) _buffer.clear(); // never let line noise grow this without bound
    return replies;
}

} // namespace hl2::cat
