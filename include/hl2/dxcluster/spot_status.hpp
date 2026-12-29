#pragma once

#include <optional>
#include <string>

#include "hl2/logbook/qso_repository.hpp"

// DX Cluster Phase 1 (2026-08-14, the project plan) - Country-
// level "needed" drives the DXCC award-progress concept (any station in
// that country counts); station-level "callWorked" is finer-grained (this
// EXACT callsign). Deliberately 11M-only - "needed" has no meaning for the
// Ham log here (see Evaluate's own remarks). Pure reuse of
// QsoRepository::WorkedBefore/CallsignWorkedBefore and
// hl2::logbook::LookupCountry (both already exist, built for Logbook
// Phase 1/this session) - no new repository logic.
namespace hl2::dxcluster {

/// Which of the four coloring buckets a spot falls into.
enum class SpotState {
    /// No DXCC match, or not the 11M band (the "needed" concept is
    /// 11M-only) - status genuinely unclear.
    Unknown,
    /// Country never worked on 11M - a brand-new one.
    Needed,
    /// Country already worked on 11M, but not this exact station.
    NewStation,
    /// This exact station already worked on 11M.
    Worked,
};

struct SpotStatusResult {
    std::optional<std::string> country;
    std::optional<bool> needed;
    std::optional<bool> callWorked;
    SpotState state = SpotState::Unknown;

    [[nodiscard]] std::string ColorHex() const;
};

class SpotStatus {
public:
    [[nodiscard]] static SpotStatusResult Evaluate(
        hl2::logbook::QsoRepository& repo, const std::string& call, const std::optional<std::string>& band);
};

} // namespace hl2::dxcluster
