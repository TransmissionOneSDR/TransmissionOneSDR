#include "hl2/hardware/antenna_switch_message_parser.hpp"

#include <algorithm>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QRegularExpression>
#include <QStringList>

namespace hl2::hardware {

namespace {
// Bool coercion: a JSON
// bool literal, a number (nonzero is true), or a string "1"/"true"/"on"
// (case-insensitive) - anything else (including a missing/null value)
// is false. Real firmware quirk, not a made-up allowance - the ESP32's
// own JSON serialization has been observed sending numeric/string forms
// for what's logically a bool.
bool CoerceBool(const QJsonValue& v) {
    if (v.isBool()) return v.toBool();
    if (v.isDouble()) return v.toDouble() != 0.0;
    if (v.isString()) {
        const QString s = v.toString().trimmed().toLower();
        return s == "1" || s == "true" || s == "on";
    }
    return false;
}

// Applies a single-index update ({"active":N} / {"port":N} /
// {"selected":N}) - the device reporting just the one relay that
// changed rather than the whole array. Only that index becomes true
// (this is a real antenna switch - exactly one port is ever selected at
// a time); the array GROWS (never shrinks) to fit an out-of-range
// index - see the ParseMessage_
// SingleIndexBeyondCurrentPortCount_GrowsStatesArray test.
// Real ESP32-based antenna switches realistically top out at a handful of
// relay ports - nowhere near this. Just a hard ceiling so a malformed or
// corrupted `{"active":N}` message (untrusted network input) can't trigger
// a multi-hundred-MB allocation attempt via an unbounded resize(index+1)
// (audit finding 2026-08-29) - real, valid indices (the existing test uses
// 5) are nowhere near this ceiling.
constexpr int kMaxAntennaPorts = 64;

void ApplySingleIndex(AntennaSwitchState& state, int index) {
    if (index < 0 || index >= kMaxAntennaPorts) return;
    if (static_cast<size_t>(index) >= state.States.size()) {
        state.States.resize(static_cast<size_t>(index) + 1, false);
    }
    for (size_t i = 0; i < state.States.size(); i++) state.States[i] = (static_cast<int>(i) == index);
}
} // namespace

bool AntennaSwitchMessageParser::ParseMessage(const QString& raw) {
    // Try the whole frame as one JSON object first (the common case).
    if (ParseOne(raw)) return true;

    // Firmware sometimes batches multiple JSON objects per WebSocket
    // frame, newline-delimited (either \r\n or bare \n) - fall back to
    // splitting and trying each line individually.
    const QStringList lines = raw.split(QRegularExpression("\r\n|\n"), Qt::SkipEmptyParts);
    if (lines.size() <= 1) return false; // nothing new to try - already failed above as a whole
    bool appliedAny = false;
    for (const QString& line : lines) {
        if (ParseOne(line)) appliedAny = true;
    }
    return appliedAny;
}

bool AntennaSwitchMessageParser::ParseOne(const QString& line) {
    const QJsonDocument doc = QJsonDocument::fromJson(line.trimmed().toUtf8());
    if (!doc.isObject()) return false; // parse failure, or a bare JSON array/scalar
    const QJsonObject obj = doc.object();
    if (obj.isEmpty()) return false;

    bool applied = false;

    if (obj.contains("auto")) {
        _state.Auto = CoerceBool(obj.value("auto"));
        applied = true;
    }
    if (obj.contains("states") && obj.value("states").isArray()) {
        const QJsonArray arr = obj.value("states").toArray();
        std::vector<bool> states;
        states.reserve(static_cast<size_t>(std::min<qsizetype>(arr.size(), kMaxAntennaPorts)));
        for (const auto& v : arr) {
            if (static_cast<int>(states.size()) >= kMaxAntennaPorts) break;   // same ceiling as ApplySingleIndex: untrusted network input
            states.push_back(CoerceBool(v));
        }
        _state.States = std::move(states);
        applied = true;
    }
    if (obj.contains("names") && obj.value("names").isArray()) {
        const QJsonArray arr = obj.value("names").toArray();
        std::vector<QString> names;
        names.reserve(static_cast<size_t>(std::min<qsizetype>(arr.size(), kMaxAntennaPorts)));
        for (const auto& v : arr) {
            if (static_cast<int>(names.size()) >= kMaxAntennaPorts) break;
            names.push_back(v.toString());
        }
        _state.Names = std::move(names);
        applied = true;
    }
    if (obj.contains("bands") && obj.value("bands").isArray()) {
        const QJsonArray arr = obj.value("bands").toArray();
        std::vector<QString> bands;
        bands.reserve(static_cast<size_t>(std::min<qsizetype>(arr.size(), kMaxAntennaPorts)));
        for (const auto& v : arr) {
            if (static_cast<int>(bands.size()) >= kMaxAntennaPorts) break;
            bands.push_back(v.toString());
        }
        _state.Bands = std::move(bands);
        applied = true;
    }
    if (obj.contains("ssid")) {
        _state.Ssid = obj.value("ssid").toString();
        applied = true;
    }
    if (obj.contains("rssi")) {
        _state.Rssi = obj.value("rssi").toInt();
        applied = true;
    }

    // Single-index partial update - three possible key names, first one
    // present wins (the real device only ever sends one at a time).
    for (const char* key : {"active", "port", "selected"}) {
        if (obj.contains(key)) {
            ApplySingleIndex(_state, obj.value(key).toInt());
            applied = true;
            break;
        }
    }

    return applied;
}

} // namespace hl2::hardware
