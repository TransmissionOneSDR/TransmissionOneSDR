#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "hl2/ft8/ft8_message.hpp"

// FT8/FT4 TX auto-sequencer (2026-10-03, user: "lets get the tx done" -
// the standard QSO exchange, Tx1-Tx6 per the QEX paper's own Section 7
// state chart that ft8_qso.hpp already cites). Deliberately Qt-free, no
// knowledge of real time/audio/PTT - pure logic, unit-testable without a
// QApplication, same "pure logic split out for testability" convention as
// ft_qso_tracker.hpp/ft8_rx_controller.hpp elsewhere in this directory.
// Shared by both FT8 and FT4 (identical message vocabulary and state
// chart - only the real slot DURATION differs, which lives entirely in
// the app layer's own scheduler, not here).
//
// The six standard messages and the exchange they form (A calls CQ, B
// replies - "theirCall"/"myCall" below are from the operator's OWN point
// of view, matching ft8_qso.hpp's own builder argument order):
//   A: CQ A GRID_A                     (CallingCq)
//   B: A B GRID_B                      (SendingReply - B's own grid, first contact)
//   A: B A -10                         (SendingReport - A's first measurement of B, no R yet)
//   B: A B R-08                        (SendingRogerReport - B acks A's report, gives its own)
//   A: B A RRR                         (SendingRrr - A confirms receipt)
//   B: A B 73                          (Sending73 - B's own courtesy close)
// A's own QSO completes on hearing B's 73; B's completes on hearing A's
// RRR (or RR73, WSJT-X's combined form) - this class advances through
// SendingRrr/Sending73 for its own calling station similarly, but has no
// logbook opinion itself: see ft_qso_tracker.hpp for the separate
// RX-side "completed QSO, ready to log" detector this app already has.
namespace hl2::gui {

enum class Ft8TxState { Idle, CallingCq, SendingReply, SendingReport, SendingRogerReport, SendingRrr, Sending73 };

class Ft8TxSequencer {
public:
    explicit Ft8TxSequencer(std::string myCall = {}, std::string myGrid = {});
    void SetMyStation(std::string myCall, std::string myGrid);

    // Arms the sequencer at `state`, transmitting on every slot whose
    // parity equals `slotParity` (0 or 1 - whatever the caller's own
    // real-time scheduler computed, e.g. from the next upcoming UTC
    // slot boundary). `targetCall` is who this exchange is with (ignored
    // for CallingCq - the target isn't known yet; it's filled in from
    // the first valid reply heard). `initialReportDb`, if given, seeds
    // the first "my report of them" value for a message type that needs
    // one (Report/RogerReport, when the operator starts mid-exchange by
    // hand rather than from a CQ); a later report sent after actually
    // hearing the other station uses that decode's own measured SNR
    // instead (see OnDecode).
    void Start(Ft8TxState state, const std::string& targetCall, std::optional<int> initialReportDb, int slotParity);

    // Aborts to Idle - MessageForSlot returns nullopt from this point on
    // until Start is called again.
    void Stop();

    // Feeds every FT8/FT4 decode (addressed to anyone) - a cheap no-op
    // unless it's both addressed to MY OWN call and relevant to the
    // exchange currently in progress (the Tx1-Tx6 advance rules above).
    // `decodeSnrDb` is that decode's own measured SNR (hl2::ft8::
    // ComputeFt8Snr/ComputeFt4Snr's output) - used as "my report of
    // them" for whichever message this advance sends next.
    void OnDecode(const hl2::ft8::StandardMessageFields& fields, double decodeSnrDb);

    // What to transmit for a slot of this parity right now, if anything.
    [[nodiscard]] std::optional<hl2::ft8::StandardMessageFields> MessageForSlot(int slotParity) const;

    // Call once after actually transmitting a MessageForSlot result -
    // counts toward kMaxRepeatsBeforeTimeout so a QSO that stalls (the
    // other station never answers) eventually gives up on its own rather
    // than repeating the same message forever unattended. Does NOT apply
    // to CallingCq itself (calling CQ and waiting indefinitely while
    // armed is the normal, intended behavior - the app layer's own
    // overall-session time limit is the backstop for that case, same
    // spirit as RemoteTxPolicy's maxPttMs/maxTuneMs).
    void NoteSent();

    [[nodiscard]] Ft8TxState State() const { return _state; }
    [[nodiscard]] const std::string& TargetCall() const { return _targetCall; }
    [[nodiscard]] int SlotParity() const { return _slotParity; }

    static constexpr int kMaxRepeatsBeforeTimeout = 6;

private:
    std::string _myCall;
    std::string _myGrid;
    Ft8TxState _state = Ft8TxState::Idle;
    int _slotParity = 0;
    std::string _targetCall;
    int _myReportOfThemDb = 0;
    int _repeatsInState = 0;
};

} // namespace hl2::gui
