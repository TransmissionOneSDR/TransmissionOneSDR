#pragma once

#include <optional>
#include <string>
#include <unordered_map>

#include "hl2/ft8/ft8_message.hpp"

// FT8/FT4 completed-QSO detection (2026-10-02, user: "auto-log FT8 QSOs
// to the existing Logbook"; FT8/FT4 TX itself shipped 2026-10-03 - see
// ft8_tx_sequencer.hpp - so this is a live detector now, not dormant
// infrastructure waiting on a feature that doesn't exist yet).
//
// Deliberately Qt-free (no QObject, no MainWindow dependency) - pure
// logic, unit-testable without a QApplication, same "pure logic split
// out for testability" convention as band_conditions.hpp/
// operator_profile.hpp/ft8_rx_controller.hpp elsewhere in this
// directory.
namespace hl2::gui {

// A 4-character Maidenhead grid: two letters A-R, two digits 0-9. Good
// enough to tell "this is a grid" apart from a signal report ("-10") or
// a closing token ("RRR"/"RR73"/"73") without pulling in
// radio_constants.hpp's own full MaidenheadToLatLon validation (which
// also accepts 6/8-character extended locators FT8/FT4's own
// gridOrReport field never carries - see ft8_message.hpp's own
// StandardMessageFields remarks). Public (not file-local to
// ft_qso_tracker.cpp) since MainWindow's own PSK Reporter upload path
// needs the identical check - same question, "is this decode's
// gridOrReport field actually usable as a locator."
[[nodiscard]] bool LooksLikeGrid(const std::string& s);

// One completed exchange, ready to become a Logbook hl2::logbook::Qso
// record - deliberately NOT that type itself (this class has no
// Logbook/SQLite dependency; the caller fills in the rest: date/time,
// frequency/band, mode name).
struct FtQsoComplete {
    std::string theirCall;
    std::string theirGrid; // empty if never learned during this exchange - a legitimate, common real-world case
};

class FtQsoTracker {
public:
    explicit FtQsoTracker(std::string myCall = {});
    void SetMyCall(std::string myCall);

    // Feeds one decoded message. Returns a completed QSO the moment a
    // message addressed to `myCall` carries one of the standard closing
    // tokens (RRR, RR73, or 73) - matching real-world FT8 logging
    // convention (any of the three ends a valid QSO; 73 is a courtesy,
    // not a requirement beyond RRR/RR73's own acknowledgment). Returns
    // std::nullopt for every other decode, including ones not addressed
    // to us at all (overheard traffic between two other stations is
    // never logged as the operator's own QSO - see this class's own
    // header remarks on why that would be wrong).
    [[nodiscard]] std::optional<FtQsoComplete> OnDecode(const hl2::ft8::StandardMessageFields& fields);

    // Clears all in-progress exchange state (e.g. on reconnect/band
    // change, where "who said what" from before no longer means
    // anything).
    void Reset();

private:
    std::string _myCall;
    // Keyed by the other station's call - what we've learned about an
    // in-progress exchange addressed to us, so a later closing token can
    // still report whatever grid we picked up earlier in the same
    // conversation.
    std::unordered_map<std::string, std::string> _knownGrids; // their call -> their grid, once seen
};

} // namespace hl2::gui
