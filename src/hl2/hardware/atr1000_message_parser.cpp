#include "hl2/hardware/atr1000_message_parser.hpp"

#include <optional>

#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

namespace hl2::hardware {

namespace {
// Real firmware/bridge quirk, confirmed from the vendor's own bundled web
// UI (ATR_Control.exe's index.html, updateTunerMeter's own
// `String(tunerRuntime.swr).trim()` handling) - swr in particular is
// sometimes a JSON string ("1.50") rather than a number. Lenient parsing
// covers both forms for both fields (fwd is handled just as generically
// there, via a plain `Number(...)` check) - std::nullopt means "field
// absent or unparseable", distinct from a genuine 0.0 reading.
std::optional<double> ParseLenientDouble(const QJsonValue& v) {
    if (v.isDouble()) return v.toDouble();
    if (v.isString()) {
        const QString s = v.toString().trimmed();
        if (s.isEmpty()) return std::nullopt;
        bool ok = false;
        const double d = s.toDouble(&ok);
        if (ok) return d;
    }
    return std::nullopt;
}

// Same bool-coercion reasoning as AntennaSwitchMessageParser's own
// CoerceBool - an independent copy, not a shared helper, matching this
// project's own established "small self-contained duplication over a
// shared abstraction for two genuinely separate hardware controllers"
// convention (see main_window.cpp's own MapSpotModeToRxMode remarks for
// the same precedent stated explicitly).
bool CoerceBool(const QJsonValue& v) {
    if (v.isBool()) return v.toBool();
    if (v.isDouble()) return v.toDouble() != 0.0;
    if (v.isString()) {
        const QString s = v.toString().trimmed().toLower();
        return s == "1" || s == "true" || s == "on";
    }
    return false;
}

// Every real command/push observed in the vendor's own web UI that carries
// a quick-tune `data.running` flag. Corrected 2026-08-31 from an earlier
// pass that used the one-key-tune command family (startOneKeyTune/
// stopOneKeyTune/one_key_tune_state) - those are the vendor UI's own
// multi-frequency BATCH wizard, which requires a user-built `params.rows`
// list this app's simple one-button Tune never builds (confirmed by
// reading index.html's own startOneKeyTuneExecution(), which always sends
// `params: { rows: oneKeyTuneRows.map(...) }`). quickTune is the real
// single-button "tune now at the radio's current live frequency" command -
// confirmed sent with NO params at all (index.html's own
// startQuickTuneExecution(): `websocket.send(JSON.stringify({ cmd:
// 'quickTune' }))`), exactly matching this app's own StartTune(). Also
// includes startQuickTune (index.html line ~20009's own response-handler
// branch: `(data.cmd === 'startQuickTune' || data.cmd === 'quickTune')` -
// the backend apparently echoes either name back depending on how a tune
// was triggered).
bool IsTuneStateCmd(const QString& cmd) {
    return cmd == "quickTune" || cmd == "startQuickTune" || cmd == "stopQuickTune" || cmd == "quick_tune_state";
}
} // namespace

Atr1000MessageKind Atr1000MessageParser::ParseMessage(const QString& raw) {
    const QJsonDocument doc = QJsonDocument::fromJson(raw.trimmed().toUtf8());
    if (!doc.isObject()) return Atr1000MessageKind::Unrecognized; // parse failure, or a bare JSON array/scalar
    const QJsonObject obj = doc.object();
    const QString cmd = obj.value("cmd").toString();
    if (cmd.isEmpty()) return Atr1000MessageKind::Unrecognized;

    if (cmd == "tuner_meter") {
        // Full-current-state push, NOT a partial delta - both fields are
        // re-derived from this one frame every time (including reverting
        // to "no reading" if a field is genuinely absent from this
        // particular frame), matching the vendor UI's own updateTunerMeter
        // behavior exactly (`tunerRuntime.fwd = (typeof data.fwd !==
        // 'undefined') ? data.fwd : null`, same for swr).
        const QJsonObject data = obj.value("data").toObject();
        const auto fwd = data.contains("fwd") ? ParseLenientDouble(data.value("fwd")) : std::nullopt;
        const auto swr = data.contains("swr") ? ParseLenientDouble(data.value("swr")) : std::nullopt;
        _meter.HasTunerForwardPowerW = fwd.has_value();
        if (fwd.has_value()) _meter.TunerForwardPowerW = *fwd;
        _meter.HasTunerSwr = swr.has_value();
        if (swr.has_value()) _meter.TunerSwr = *swr;
        return Atr1000MessageKind::Meter;
    }

    if (IsTuneStateCmd(cmd)) {
        // A request-response's own `success:false` carries no usable
        // `data.running` (the vendor UI's own failure branches for these
        // commands only ever show a toast, never touch its
        // oneKeyTuneTaskState) - don't touch the last-known state on a
        // failure.
        if (obj.contains("success") && !obj.value("success").toBool()) return Atr1000MessageKind::Unrecognized;
        const QJsonObject data = obj.value("data").toObject();
        if (!data.contains("running")) return Atr1000MessageKind::Unrecognized;
        _tuneState.Running = CoerceBool(data.value("running"));
        return Atr1000MessageKind::TuneState;
    }

    // Every other real command this app sends but doesn't track state for
    // (getTunerList - see Atr1000Controller's own remarks) or hasn't seen -
    // deliberately not an error, just nothing recognized in this message.
    return Atr1000MessageKind::Unrecognized;
}

} // namespace hl2::hardware
