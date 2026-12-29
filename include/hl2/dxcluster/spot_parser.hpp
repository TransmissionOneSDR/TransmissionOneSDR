#pragma once

#include <chrono>
#include <optional>
#include <string>

// DX Cluster Phase 1 (2026-08-14, the project plan) - a real
// DX cluster line parser (see spot_parser.cpp's own remarks). Pure parsing logic, zero socket/GUI
// dependency, same "extract pure logic for tests" discipline this project
// already applies elsewhere (CommandControlFrame, IqPacketParser, etc).
namespace hl2::dxcluster {

/// One DX cluster spot.
struct Spot {
    std::string spotter;
    double freqKhz = 0.0;
    std::string dx;
    std::string comment;
    std::string mode;
    std::string band;
    /// Zero-padded HHMM (or HHMMZ trimmed to HHMM) as reported by the
    /// cluster - normalized by SpotParser::NormalizeTime, not re-derived
    /// from timestamp (clusters report their own UTC time).
    std::string time;
    std::chrono::system_clock::time_point timestamp = std::chrono::system_clock::now();
    /// Which saved server this spot arrived from - the host's first
    /// dot-separated label, uppercased (see ClusterConnection::SourceLabel).
    /// Set by ClusterConnection, not
    /// SpotParser (the parser only sees the raw line).
    std::string src;
};

class SpotParser {
public:
    /// "DX de SPOTTER[:]  FREQ  CALL  [comment]  HHMM[Z]" - the live spot
    /// format DXSpider streams unsolicited. Returns std::nullopt if the
    /// line doesn't match or its frequency doesn't parse as a float >= 100
    /// (kHz).
    [[nodiscard]] static std::optional<Spot> TryParseLiveSpot(const std::string& rawLine);

    /// SH/DX history: "FREQ  CALL  DD-Mon-YYYY  HHMM[Z]  [comment]  <SPOTTER>".
    [[nodiscard]] static std::optional<Spot> TryParseHistorySpot(const std::string& rawLine);

    /// SH/DX history lines carry no explicit mode marker from the cluster -
    /// shared by both parsers (a comment that names a specific sideband is
    /// trusted directly; a bare "SSB" falls back to the standard
    /// convention: LSB below 10 MHz, USB at 10 MHz and up), including an
    /// 11M freeband AM/USB heuristic.
    [[nodiscard]] static std::string DetectMode(double freqKhz, const std::string& comment);

    [[nodiscard]] static std::string FreqToBand(double khz);

    /// Clusters send HHMM with no leading zero before 1000Z ("834") and an
    /// optional trailing "Z" - zero-pad to a stable 4-digit HHMM.
    [[nodiscard]] static std::string NormalizeTime(const std::string& raw);

    /// How many minutes ago the cluster's own HHMM (UTC) was, at `now`; across midnight too. A time a little ahead of `now` (the
    /// spotter's clock) counts as 0. -1 when `hhmm` is not a time.
    [[nodiscard]] static int AgeMinutes(const std::string& hhmm, std::chrono::system_clock::time_point now);
};

} // namespace hl2::dxcluster
