#include "ft8_tx_sequencer.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

#include "hl2/ft8/ft8_qso.hpp"

namespace hl2::gui {

namespace {

// Same grid-shape check as ft_qso_tracker.cpp's own LooksLikeGrid (not
// reused directly - that one also treats RRR/RR73 specially for the
// RX-side QSO-completion question this class doesn't need to ask).
bool LooksLikeFt8Grid(const std::string& s) {
    return s.size() == 4 && s[0] >= 'A' && s[0] <= 'R' && s[1] >= 'A' && s[1] <= 'R' &&
           std::isdigit(static_cast<unsigned char>(s[2])) && std::isdigit(static_cast<unsigned char>(s[3]));
}

// A bare signal report ("-10", "+02") - always signed, 1-2 digits. The
// ackR flag (not this string) carries whether it's a roger-report.
bool LooksLikeFt8Report(const std::string& s) {
    if (s.size() < 2 || s.size() > 3) return false;
    if (s[0] != '+' && s[0] != '-') return false;
    for (size_t i = 1; i < s.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(s[i]))) return false;
    }
    return true;
}

// Clamped to a sane real-world range, well inside ft8_message.cpp's own
// encodable -30..+99 - a measured SNR this far out either way is already
// meaningless as a "report" in normal operation.
std::string FormatReport(int db) {
    db = std::clamp(db, -30, 30);
    char buf[8];
    std::snprintf(buf, sizeof(buf), "%+03d", db);
    return std::string(buf);
}

} // namespace

Ft8TxSequencer::Ft8TxSequencer(std::string myCall, std::string myGrid)
    : _myCall(std::move(myCall)), _myGrid(std::move(myGrid)) {}

void Ft8TxSequencer::SetMyStation(std::string myCall, std::string myGrid) {
    _myCall = std::move(myCall);
    _myGrid = std::move(myGrid);
}

void Ft8TxSequencer::Start(Ft8TxState state, const std::string& targetCall, std::optional<int> initialReportDb,
                            int slotParity) {
    _state = state;
    _targetCall = (state == Ft8TxState::CallingCq) ? std::string() : targetCall;
    _myReportOfThemDb = initialReportDb.value_or(0);
    _slotParity = slotParity;
    _repeatsInState = 0;
}

void Ft8TxSequencer::Stop() {
    _state = Ft8TxState::Idle;
    _targetCall.clear();
    _repeatsInState = 0;
}

void Ft8TxSequencer::OnDecode(const hl2::ft8::StandardMessageFields& fields, double decodeSnrDb) {
    if (_state == Ft8TxState::Idle) return;
    if (fields.call1 != _myCall) return; // not addressed to me - overheard traffic between two other stations

    switch (_state) {
    case Ft8TxState::Idle:
        break;
    case Ft8TxState::CallingCq:
        // A reply to my CQ: addressed to me, carries a grid (first
        // contact - not a report or closing token), no R-acknowledgment
        // yet (ackR is only ever set from the SECOND report onward).
        // A reply that involves a long (11 m) call has no room for a grid, so a bare one counts too.
        if (!fields.ackR && !fields.call2.empty() && fields.call2 != "<...>" &&
            (fields.gridOrReport.empty() || LooksLikeFt8Grid(fields.gridOrReport))) {
            _targetCall = fields.call2;
            _myReportOfThemDb = static_cast<int>(std::lround(decodeSnrDb));
            _state = Ft8TxState::SendingReport;
            _repeatsInState = 0;
        }
        break;
    case Ft8TxState::SendingReply:
        // Their first report to me - no R yet, since this is their own
        // first measurement of my signal, not an acknowledgment of mine.
        if (fields.call2 == _targetCall && !fields.ackR && LooksLikeFt8Report(fields.gridOrReport)) {
            _myReportOfThemDb = static_cast<int>(std::lround(decodeSnrDb));
            _state = Ft8TxState::SendingRogerReport;
            _repeatsInState = 0;
        }
        break;
    case Ft8TxState::SendingReport:
        // Their roger-report: acknowledges mine (ackR), gives their own back.
        if (fields.call2 == _targetCall && fields.ackR && LooksLikeFt8Report(fields.gridOrReport)) {
            _state = Ft8TxState::SendingRrr;
            _repeatsInState = 0;
        }
        break;
    case Ft8TxState::SendingRogerReport:
        if (fields.call2 == _targetCall && (fields.gridOrReport == "RRR" || fields.gridOrReport == "RR73")) {
            _state = Ft8TxState::Sending73;
            _repeatsInState = 0;
        }
        break;
    case Ft8TxState::SendingRrr:
        // Their 73 confirms the QSO from my side too - nothing more to send.
        if (fields.call2 == _targetCall && (fields.gridOrReport == "73" || fields.gridOrReport == "RR73")) {
            Stop();
        }
        break;
    case Ft8TxState::Sending73:
        break; // nothing further to wait for - NoteSent's own repeat timeout ends this state
    }
}

std::optional<hl2::ft8::StandardMessageFields> Ft8TxSequencer::MessageForSlot(int slotParity) const {
    if (_state == Ft8TxState::Idle || slotParity != _slotParity) return std::nullopt;
    switch (_state) {
    case Ft8TxState::Idle:
        return std::nullopt;
    case Ft8TxState::CallingCq:
        return hl2::ft8::BuildCqMessage(_myCall, _myGrid);
    case Ft8TxState::SendingReply:
        return hl2::ft8::BuildReplyMessage(_targetCall, _myCall, _myGrid);
    case Ft8TxState::SendingReport:
        return hl2::ft8::BuildReportMessage(_targetCall, _myCall, FormatReport(_myReportOfThemDb));
    case Ft8TxState::SendingRogerReport:
        return hl2::ft8::BuildRogerReportMessage(_targetCall, _myCall, FormatReport(_myReportOfThemDb));
    case Ft8TxState::SendingRrr:
        return hl2::ft8::BuildRrrMessage(_targetCall, _myCall);
    case Ft8TxState::Sending73:
        return hl2::ft8::Build73Message(_targetCall, _myCall);
    }
    return std::nullopt;
}

void Ft8TxSequencer::NoteSent() {
    if (_state == Ft8TxState::Idle || _state == Ft8TxState::CallingCq) return;
    if (++_repeatsInState >= kMaxRepeatsBeforeTimeout) Stop();
}

} // namespace hl2::gui
