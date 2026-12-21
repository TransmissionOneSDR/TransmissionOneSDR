#pragma once

#include <string>
#include <vector>

#include "hl2/logbook/qso_repository.hpp"

// Cabrillo 3.0 export, the log format contest sponsors ask for. Free functions on plain Qso structs, like adif.hpp.
namespace hl2::logbook {

struct CabrilloHeader {
    std::string callsign;            // the operator's own call
    std::string contest;             // the sponsor's contest name, e.g. "CQ-WW-SSB"
    std::string categoryOperator = "SINGLE-OP";
    std::string categoryBand = "ALL";
    std::string categoryMode;        // e.g. "SSB"; left out when empty
    std::string categoryPower = "LOW";
    std::string name;                // optional, for the NAME: line
};

/// Cabrillo mode letters: PH (USB/LSB/AM/FM/SSB), CW, RY (RTTY), DG (everything digital, incl. FT8/FT4). Unknown modes map to PH.
[[nodiscard]] std::string CabrilloMode(const std::string& mode);

/// One "QSO:" line: frequency in kHz, mode, UTC date and time, own call, sent RST + exchange, worked call, received RST + exchange. The exchanges
/// come from the QSO's stxString / srxString; a missing one is written as a single dash so the columns stay aligned.
[[nodiscard]] std::string CabrilloQsoLine(const Qso& qso, const std::string& ownCall);

/// START-OF-LOG ... END-OF-LOG with every QSO in the order given.
[[nodiscard]] std::string ExportCabrillo(const std::vector<Qso>& qsos, const CabrilloHeader& header);

} // namespace hl2::logbook
