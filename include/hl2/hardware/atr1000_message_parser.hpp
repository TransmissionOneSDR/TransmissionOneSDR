#pragma once

#include <QString>

// Confirmed real ATR_Control.exe (Antuner ATR-1000 automatic antenna
// tuner's own vendor PC bridge app - see Atr1000Controller's own header
// remarks for the full transport/envelope) local WebSocket JSON API. This
// class is the pure, stateful message decoder half (same "controller owns
// the transport, a separate class owns parsing" split as
// AntennaSwitchMessageParser/AntennaSwitchController) - no QWebSocket
// dependency at all, so it's directly unit-testable against raw JSON
// strings, same convention as every other *_message_parser.hpp in this
// project.
//
// Deliberately named/scoped Atr1000... throughout, including the struct
// field names below - NOT a bare "Swr"/"ForwardPower". This app has two
// OTHER, genuinely different SWR/forward-power readings at two other
// points in the signal chain (the HL2 board's own onboard reflected-power
// ADC, and the Juma amplifier's own bridge - see JumaStatus::Swr); this
// one is the ATR-1000 tuner's own bridge reading, downstream of both, at/
// near the antenna. All three are meant to coexist as separate readings.
namespace hl2::hardware {

/// Live tuner_meter reading. Both fields are optional/nullable rather than
/// defaulting to 0 - a genuine "no reading yet" (e.g. tuner idle, no RF
/// present, or ATR_Control.exe just connected and hasn't pushed a frame
/// yet) must stay distinguishable from an actual 0W/1.0 SWR reading, same
/// reasoning as AmplifierWindow's own PaTemperatureC sentinel handling.
struct Atr1000MeterReading {
    double TunerForwardPowerW = 0.0;
    bool HasTunerForwardPowerW = false;
    double TunerSwr = 1.0;
    bool HasTunerSwr = false;
};

/// Quick-tune task state, per quickTune/startQuickTune/stopQuickTune's own
/// response `data.running` field (also pushed unsolicited as a
/// `quick_tune_state` message while a tune is in progress - the vendor's
/// own bundled web UI handles both identically, see
/// Atr1000MessageParser.cpp's own remarks). Corrected 2026-08-31 from the
/// vendor's OTHER, similarly-named multi-frequency batch-tune wizard
/// command family (startOneKeyTune/etc) - see Atr1000Controller.hpp's own
/// remarks for the full story.
struct Atr1000TuneState {
    bool Running = false;
};

enum class Atr1000MessageKind {
    Unrecognized, // parse failure, a command this app doesn't track state for (e.g. getTunerList), or a failed (`success:false`) tune-state response
    Meter,        // Meter() changed
    TuneState,    // TuneState() changed
};

/// Stateful parser for ATR_Control.exe's own real WebSocket JSON API -
/// holds the last-known-good TuneState() across however many messages have
/// arrived so far, same shape as AntennaSwitchMessageParser, EXCEPT for
/// tuner_meter specifically: each tuner_meter frame is a full current-state
/// push (both fields re-derived from that one frame), not a partial delta
/// to accumulate - see ParseMessage's own .cpp remarks.
class Atr1000MessageParser {
public:
    /// Parses one raw WebSocket text frame (the `{"cmd":...}` envelope -
    /// see Atr1000Controller's own header remarks).
    Atr1000MessageKind ParseMessage(const QString& raw);

    [[nodiscard]] const Atr1000MeterReading& Meter() const { return _meter; }
    [[nodiscard]] const Atr1000TuneState& TuneState() const { return _tuneState; }

private:
    Atr1000MeterReading _meter;
    Atr1000TuneState _tuneState;
};

} // namespace hl2::hardware
