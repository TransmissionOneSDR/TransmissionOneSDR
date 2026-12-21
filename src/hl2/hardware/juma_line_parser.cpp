#include "hl2/hardware/juma_line_parser.hpp"

#include <cctype>
#include <charconv>
#include <cmath>
#include <sstream>
#include <string>
#include <vector>

namespace hl2::hardware {

namespace {
std::vector<std::string> SplitFields(const std::string& raw) {
    std::vector<std::string> fields;
    std::string current;
    for (char c : raw) {
        if (c == ':') {
            fields.push_back(current);
            current.clear();
        } else {
            current += c;
        }
    }
    fields.push_back(current);
    return fields;
}

// Strips embedded \r, \n, \0 (can appear mid-field, not just at the very
// end - real observed behavior, not a hypothetical), then trims leading/
// trailing whitespace.
std::string CleanField(const std::string& raw) {
    std::string cleaned;
    cleaned.reserve(raw.size());
    for (char c : raw) {
        if (c != '\r' && c != '\n' && c != '\0') cleaned += c;
    }
    size_t start = cleaned.find_first_not_of(" \t");
    size_t end = cleaned.find_last_not_of(" \t");
    if (start == std::string::npos) return "";
    return cleaned.substr(start, end - start + 1);
}

bool TryParseDouble(const std::string& s, double& out) {
    if (s.empty()) return false;
    try {
        size_t idx = 0;
        out = std::stod(s, &idx);
        // "nan" / "inf" parse successfully but are never a real reading; a garbled frame must not become an infinite SWR that trips the protection.
        return idx > 0 && std::isfinite(out);
    } catch (...) {
        return false;
    }
}

int ParseIntOr(const std::string& s, int fallback) {
    if (s.empty()) return fallback;
    try {
        return std::stoi(s);
    } catch (...) {
        return fallback;
    }
}

bool Contains(const std::string& s, char c) { return s.find(c) != std::string::npos; }

// Debounce a Band/Gain reading - see JumaLineParser.hpp's own remarks
// for the exact semantics this must match (a stateful debounce, confirmed
// against this project's own test suite - tests/hardware/juma_line_parser_tests.cpp).
void DebounceUpdate(int newValue, int& committed, int& pendingValue, int& pendingCount, int required) {
    if (newValue == committed) {
        pendingCount = 0;
        return;
    }
    if (newValue == pendingValue && pendingCount > 0) {
        pendingCount++;
        if (pendingCount >= required) {
            committed = newValue;
            pendingCount = 0;
        }
    } else {
        pendingValue = newValue;
        pendingCount = 1;
    }
}
} // namespace

bool JumaLineParser::ParseLine(const std::string& raw) {
    std::vector<std::string> fields = SplitFields(raw);
    for (auto& f : fields) f = CleanField(f);
    if (fields.size() < 13) return false; // echo or noise, not a real 13-field status frame

    // f[0]: operate state.
    const bool hasO = Contains(fields[0], 'O');
    const bool hasS = Contains(fields[0], 'S');
    _status.Operate = (fields[0] == "O") || (hasO && !hasS);

    // f[4]/f[5]: band/gain, debounced.
    // Hardened 2026-10-08 (user: the amplifier sometimes changes to the wrong band during transmission). RF getting into the serial
    // line while transmitting can garble a status frame, and two garbled frames in a row used to be enough to commit a wrong band:
    //  - a band outside 1..10 or a gain outside 1..4 (an unparsable field reads as 0) is noise, so it is ignored instead of being
    //    counted as a reading;
    //  - while the frame says the amplifier is transmitting, a CHANGE needs kTxConfirmations agreeing readings (about 1.2 s at the
    //    300 ms poll) instead of 2, because a real band change in the middle of a transmission is rare and RF bursts are short.
    // The first band/gain after connecting (nothing committed yet) still commits on 2 readings.
    constexpr int kTxConfirmations = 4;
    const bool framesTx = !fields[12].empty() && (fields[12][0] == 'T' || (Contains(fields[12], 'T') && !Contains(fields[12], 'R')));
    const int bandReading = ParseIntOr(fields[4], 0);
    const int gainReading = ParseIntOr(fields[5], 0);
    if (bandReading >= 1 && bandReading <= 10) {
        DebounceUpdate(bandReading, _status.Band, _pendingBand, _pendingBandCount, (framesTx && _status.Band != 0) ? kTxConfirmations : 2);
    }
    if (gainReading >= 1 && gainReading <= 4) {
        DebounceUpdate(gainReading, _status.Gain, _pendingGain, _pendingGainCount, (framesTx && _status.Gain != 0) ? kTxConfirmations : 2);
    }

    // f[6]: SWR - falls back to 1.0 both when unparsable AND when
    // exactly 0.0 (deliberate quirk mirroring the JS source's
    // `parseFloat(x) || 1.0`, where 0 is falsy in JS - NOT a bug).
    double swr = 0.0;
    _status.Swr = (TryParseDouble(fields[6], swr) && swr != 0.0) ? swr : 1.0;

    // f[7]/f[8]/f[10]: volts/current/temp - null (nullopt) if unparsable,
    // never defaulted to 0.
    double v = 0.0;
    _status.SupplyVolts = TryParseDouble(fields[7], v) ? std::optional(v) : std::nullopt;
    double c = 0.0;
    _status.CurrentAmps = TryParseDouble(fields[8], c) ? std::optional(c) : std::nullopt;
    double t = 0.0;
    _status.PaTemperatureC = TryParseDouble(fields[10], t) ? std::optional(t) : std::nullopt;

    // f[9]: forward power - defaults to 0.0 (not null) if unparsable.
    double fwd = 0.0;
    _status.ForwardPowerWatts = TryParseDouble(fields[9], fwd) ? fwd : 0.0;

    // f[11]: fan speed - defaults to 0 if unparsable.
    _status.FanSpeed = ParseIntOr(fields[11], 0);

    // f[12]: TX/RX.
    const bool firstIsT = !fields[12].empty() && fields[12][0] == 'T';
    const bool hasT = Contains(fields[12], 'T');
    const bool hasR = Contains(fields[12], 'R');
    _status.Tx = fields[12].empty() ? false : (firstIsT || (hasT && !hasR));

    return true;
}

} // namespace hl2::hardware
