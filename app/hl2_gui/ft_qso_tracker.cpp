#include "ft_qso_tracker.hpp"

namespace hl2::gui {

namespace {
bool IsClosingToken(const std::string& gridOrReport) {
    return gridOrReport == "RRR" || gridOrReport == "RR73" || gridOrReport == "73";
}
} // namespace

bool LooksLikeGrid(const std::string& s) {
    if (s.size() != 4) return false;
    return s[0] >= 'A' && s[0] <= 'R' && s[1] >= 'A' && s[1] <= 'R' && s[2] >= '0' && s[2] <= '9' && s[3] >= '0' &&
           s[3] <= '9';
}

FtQsoTracker::FtQsoTracker(std::string myCall) : _myCall(std::move(myCall)) {}

void FtQsoTracker::SetMyCall(std::string myCall) {
    if (_myCall != myCall) Reset(); // a different operator callsign invalidates any in-progress exchange state
    _myCall = std::move(myCall);
}

void FtQsoTracker::Reset() { _knownGrids.clear(); }

std::optional<FtQsoComplete> FtQsoTracker::OnDecode(const hl2::ft8::StandardMessageFields& fields) {
    // call1 is the addressee, call2 the sender (see ft8_qso.hpp's own
    // remarks on the protocol's "first call = addressee, second =
    // sender" convention) - only messages addressed TO us are ever part
    // of our own QSO, never traffic between two other stations.
    if (_myCall.empty() || fields.call1 != _myCall) return std::nullopt;

    const std::string& theirCall = fields.call2;
    if (theirCall.empty() || theirCall.front() == '<') return std::nullopt; // an unknown hashed call is never logged

    // Closing tokens checked FIRST, deliberately - "RR73" is both a
    // reserved closing token AND, shape-wise, a string LooksLikeGrid
    // would also accept (R is a valid grid-field letter, 7/3 are valid
    // grid-square digits). The wire protocol itself resolves this
    // ambiguity at the bit level (a message-type tag, not the resulting
    // string - see ft8_message.hpp's own StandardMessageFields remarks),
    // which isn't available this far downstream of UnpackStandardMessage;
    // treating "RR73" as the closing token is correct for every real
    // closing message, and wrong only in the astronomically rare case of
    // a station whose actual grid square happens to BE "RR73" - an
    // accepted, documented tradeoff, not an oversight.
    if (IsClosingToken(fields.gridOrReport)) {
        FtQsoComplete result;
        result.theirCall = theirCall;
        auto gridIt = _knownGrids.find(theirCall);
        if (gridIt != _knownGrids.end()) result.theirGrid = gridIt->second;
        _knownGrids.erase(theirCall); // this exchange is done - don't let a later, unrelated message reuse its grid
        return result;
    }

    if (LooksLikeGrid(fields.gridOrReport)) {
        _knownGrids[theirCall] = fields.gridOrReport;
        return std::nullopt;
    }

    return std::nullopt; // a signal report or blank exchange - not a completion on its own
}

} // namespace hl2::gui
