#pragma once

#include <cstdint>
#include <string>
#include <vector>

// PSK Reporter's real UDP/IPFIX wire protocol (2026-10-02) - verified
// byte-for-byte against WSJT-X's own real psk_reporter.cpp source (via
// its JTDX-project fork, same upload code), not derived from prose
// documentation alone or guessed: sending malformed packets to a real,
// shared, public spot database other operators rely on would be worse
// than not building this at all. Every template/field byte sequence
// below was cross-checked against that source's own literal hex
// constants, including an independent arithmetic check (each template's
// own declared Set Length matches the byte count this module actually
// produces for it, computed by hand before writing a line of this file).
//
// Plain functions, no Qt/network dependency - the actual UDP send lives
// in pskreporter_uploader.hpp/.cpp. Deliberately separate so this binary
// encoding can be round-trip-tested locally (a matching decoder lives in
// this module's own test file) without ever needing to contact the real
// report.pskreporter.info server.
namespace hl2::gui {

struct PskReporterSenderSpot {
    std::string call;                  // the decoded station's own callsign
    double frequencyHz = 0.0;
    int snrDb = 0;                     // signed, matches the real protocol's own 1-byte signed field
    std::string mode;                  // ADIF mode value, e.g. "FT8"
    std::string grid;                  // the decoded station's own grid - may be empty (not always known)
    int64_t flowStartUnixSeconds = 0;  // decode time
};

// Builds one complete IPFIX/UDP datagram ready to send as-is.
// `receiverCall`/`receiverGrid` are THIS station's own identity (the
// uploader); `decodingSoftware` identifies this app. `spots` is batched
// into ONE packet - the real protocol's own rule ("no more than one
// [packet] every five minutes") means a caller should accumulate
// several decodes and call this once per batch, not once per decode
// (see pskreporter_uploader.hpp's own batching remarks).
[[nodiscard]] std::vector<uint8_t> BuildPskReporterPacket(
    const std::string& receiverCall, const std::string& receiverGrid, const std::string& decodingSoftware,
    const std::vector<PskReporterSenderSpot>& spots, uint32_t sequenceNumber, uint32_t sessionId,
    int64_t nowUnixSeconds);

// One decoded sender/spot record, read back out of a packet this module
// itself built - the round-trip test's own decode side. Not a general
// IPFIX parser (doesn't need to be - this only ever reads back packets
// BuildPskReporterPacket itself just produced, to confirm the encoding
// is self-consistent).
struct DecodedPskReporterSpot {
    std::string call;
    uint32_t frequencyHz = 0;
    int snrDb = 0;
    std::string mode;
    std::string grid;
    uint32_t flowStartUnixSeconds = 0;
};

struct DecodedPskReporterPacket {
    std::string receiverCall;
    std::string receiverGrid;
    std::string decodingSoftware;
    std::vector<DecodedPskReporterSpot> spots;
    bool valid = false; // false if the buffer isn't shaped like a packet this module would have built
};

// The test-only inverse of BuildPskReporterPacket - walks the exact
// template/data-record layout this module produces (not a general IPFIX
// decoder) and reads the values back out, for the round-trip test to
// compare against what was put in.
[[nodiscard]] DecodedPskReporterPacket DecodePskReporterPacketForTest(const std::vector<uint8_t>& packet);

} // namespace hl2::gui
