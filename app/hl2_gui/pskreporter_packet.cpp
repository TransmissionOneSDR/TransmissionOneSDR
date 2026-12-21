#include "pskreporter_packet.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace hl2::gui {

namespace {
// PSK Reporter's own real IANA Private Enterprise Number (confirmed
// against WSJT-X's own source - every enterprise-specific field
// specifier below carries this as its trailing 4 bytes).
constexpr uint32_t kEnterpriseNumber = 30351; // 0x0000768F
constexpr uint16_t kRxTemplateId = 0x50E2;
constexpr uint16_t kTxTemplateId = 0x50E3;
// Real protocol's own cap ("Maximum: 254 bytes per field" - a 1-byte
// length prefix could in principle reach 255, but the real reference
// implementation's own convention reserves 255 as a sentinel it never
// actually emits, so this module doesn't either).
constexpr size_t kMaxFieldBytes = 254;

void PutU8(std::vector<uint8_t>& buf, uint8_t v) { buf.push_back(v); }
void PutU16BE(std::vector<uint8_t>& buf, uint16_t v) {
    buf.push_back(static_cast<uint8_t>(v >> 8));
    buf.push_back(static_cast<uint8_t>(v));
}
void PutU32BE(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>(v >> 24));
    buf.push_back(static_cast<uint8_t>(v >> 16));
    buf.push_back(static_cast<uint8_t>(v >> 8));
    buf.push_back(static_cast<uint8_t>(v));
}
void PutLenStr(std::vector<uint8_t>& buf, const std::string& s) {
    const size_t n = std::min(s.size(), kMaxFieldBytes);
    PutU8(buf, static_cast<uint8_t>(n));
    buf.insert(buf.end(), s.begin(), s.begin() + static_cast<std::string::difference_type>(n));
}
void PutEnterpriseFieldSpec(std::vector<uint8_t>& buf, uint16_t ieId, uint16_t length) {
    PutU16BE(buf, static_cast<uint16_t>(0x8000u | ieId));
    PutU16BE(buf, length);
    PutU32BE(buf, kEnterpriseNumber);
}
// Patches a previously-reserved 2-byte big-endian length placeholder at
// `lenPos` with `buf.size()` (the set/record's own self-inclusive
// length, matching the real protocol's own convention - confirmed via
// WSJT-X's own `length()/2` pattern, hex-string-halved, here just the
// direct byte count since this module builds raw bytes, not a hex
// string).
void PatchU16BE(std::vector<uint8_t>& buf, size_t lenPos, uint16_t value) {
    buf[lenPos] = static_cast<uint8_t>(value >> 8);
    buf[lenPos + 1] = static_cast<uint8_t>(value);
}

// Options Template Set (Set ID 3 - receiver info is exporter/process
// metadata, not a flow record, matching real IPFIX's own Options
// Template intent) describing the 4-field receiver info record (Template
// ID 0x50E2). Fixed, 44 bytes - verified by hand against WSJT-X's own
// "0003002C50E200040000" + 4 field specs + "0000" byte sequence before
// writing this function (0x2C == 44 == 10-byte header + 4*8-byte fields
// + 2-byte padding, confirmed by arithmetic, not just copied).
std::vector<uint8_t> BuildRxTemplateSet() {
    std::vector<uint8_t> buf;
    PutU16BE(buf, 0x0003);
    const size_t lenPos = buf.size();
    PutU16BE(buf, 0); // patched below
    PutU16BE(buf, kRxTemplateId);
    PutU16BE(buf, 4); // field count
    PutU16BE(buf, 0); // scope field count (none)
    PutEnterpriseFieldSpec(buf, 2, 0xFFFF);  // receiverCallsign (variable length)
    PutEnterpriseFieldSpec(buf, 4, 0xFFFF);  // receiverLocator
    PutEnterpriseFieldSpec(buf, 8, 0xFFFF);  // decodingSoftware
    PutEnterpriseFieldSpec(buf, 9, 0xFFFF);  // antennaInformation
    PutU16BE(buf, 0);                        // 4-byte-boundary padding
    PatchU16BE(buf, lenPos, static_cast<uint16_t>(buf.size()));
    return buf;
}

// Template Set (Set ID 2, standard) describing the 7-field sender/spot
// record (Template ID 0x50E3). Fixed, 60 bytes - same hand-verified-
// before-writing arithmetic as the Rx template (0x3C == 60 == 8-byte
// header + 6*8-byte enterprise fields + 1*4-byte standard field, the
// last one with NO trailing PEN since flowStartSeconds, IE 150/0x0096,
// isn't an enterprise-specific element).
std::vector<uint8_t> BuildTxTemplateSet() {
    std::vector<uint8_t> buf;
    PutU16BE(buf, 0x0002);
    const size_t lenPos = buf.size();
    PutU16BE(buf, 0);
    PutU16BE(buf, kTxTemplateId);
    PutU16BE(buf, 7); // field count
    PutEnterpriseFieldSpec(buf, 1, 0xFFFF);  // senderCallsign
    PutEnterpriseFieldSpec(buf, 5, 4);       // frequency, Hz, 4 bytes
    PutEnterpriseFieldSpec(buf, 6, 1);       // sNR, 1 byte signed
    PutEnterpriseFieldSpec(buf, 10, 0xFFFF); // mode
    PutEnterpriseFieldSpec(buf, 3, 0xFFFF);  // senderLocator
    PutEnterpriseFieldSpec(buf, 11, 1);      // informationSource, 1 byte
    PutU16BE(buf, 0x0096);
    PutU16BE(buf, 4); // flowStartSeconds - standard IE, no enterprise number
    PatchU16BE(buf, lenPos, static_cast<uint16_t>(buf.size()));
    return buf;
}

std::vector<uint8_t> BuildRxDataRecord(const std::string& call, const std::string& grid,
                                         const std::string& software) {
    std::vector<uint8_t> buf;
    PutU16BE(buf, kRxTemplateId); // a data set's own Set ID IS the template ID it conforms to
    const size_t lenPos = buf.size();
    PutU16BE(buf, 0);
    PutLenStr(buf, call);
    PutLenStr(buf, grid);
    PutLenStr(buf, software);
    PutLenStr(buf, ""); // antennaInformation - nothing to report, an empty length-prefixed string is valid
    PutU16BE(buf, 0);   // padding, matching the real reference implementation's own fixed trailing "0000"
    PatchU16BE(buf, lenPos, static_cast<uint16_t>(buf.size()));
    return buf;
}

std::vector<uint8_t> BuildTxDataRecord(const std::vector<PskReporterSenderSpot>& spots) {
    std::vector<uint8_t> buf;
    PutU16BE(buf, kTxTemplateId);
    const size_t lenPos = buf.size();
    PutU16BE(buf, 0);
    for (const auto& spot : spots) {
        PutLenStr(buf, spot.call);
        PutU32BE(buf, static_cast<uint32_t>(std::lround(spot.frequencyHz)));
        PutU8(buf, static_cast<uint8_t>(static_cast<int8_t>(std::clamp(spot.snrDb, -128, 127))));
        PutLenStr(buf, spot.mode);
        PutLenStr(buf, spot.grid);
        PutU8(buf, 1); // informationSource = 1 ("automatically extracted" - this is a software decode, never a manual QSO log entry)
        PutU32BE(buf, static_cast<uint32_t>(spot.flowStartUnixSeconds));
    }
    PutU16BE(buf, 0); // padding, matching the real reference implementation's own fixed trailing "0000"
    PatchU16BE(buf, lenPos, static_cast<uint16_t>(buf.size()));
    return buf;
}
} // namespace

std::vector<uint8_t> BuildPskReporterPacket(
    const std::string& receiverCall, const std::string& receiverGrid, const std::string& decodingSoftware,
    const std::vector<PskReporterSenderSpot>& spots, uint32_t sequenceNumber, uint32_t sessionId,
    int64_t nowUnixSeconds) {
    std::vector<uint8_t> packet;
    PutU16BE(packet, 0x000A); // IPFIX version
    const size_t lenPos = packet.size();
    PutU16BE(packet, 0); // patched below - the WHOLE packet's own self-inclusive length
    PutU32BE(packet, static_cast<uint32_t>(nowUnixSeconds));
    PutU32BE(packet, sequenceNumber);
    PutU32BE(packet, sessionId);

    // Templates sent in every packet (matches the real reference
    // implementation's own behavior, not the general IPFIX spec's
    // "periodic resend is enough" allowance - simpler, and what's
    // actually proven to work against the real server) - two fixed
    // template sets, then the receiver info record, then the batch of
    // sender/spot records.
    const auto rxTemplate = BuildRxTemplateSet();
    const auto txTemplate = BuildTxTemplateSet();
    packet.insert(packet.end(), rxTemplate.begin(), rxTemplate.end());
    packet.insert(packet.end(), txTemplate.begin(), txTemplate.end());

    const auto rxData = BuildRxDataRecord(receiverCall, receiverGrid, decodingSoftware);
    const auto txData = BuildTxDataRecord(spots);
    packet.insert(packet.end(), rxData.begin(), rxData.end());
    packet.insert(packet.end(), txData.begin(), txData.end());

    PatchU16BE(packet, lenPos, static_cast<uint16_t>(packet.size()));
    return packet;
}

namespace {
// Test-only reader helpers - mirror the Put* writers above exactly.
struct Reader {
    const std::vector<uint8_t>& buf;
    size_t pos = 0;
    [[nodiscard]] bool HasBytes(size_t n) const { return pos + n <= buf.size(); }
    uint16_t GetU16BE() {
        const uint16_t v = static_cast<uint16_t>((buf[pos] << 8) | buf[pos + 1]);
        pos += 2;
        return v;
    }
    uint32_t GetU32BE() {
        const uint32_t v = (static_cast<uint32_t>(buf[pos]) << 24) | (static_cast<uint32_t>(buf[pos + 1]) << 16) |
                            (static_cast<uint32_t>(buf[pos + 2]) << 8) | static_cast<uint32_t>(buf[pos + 3]);
        pos += 4;
        return v;
    }
    uint8_t GetU8() { return buf[pos++]; }
    std::string GetLenStr() {
        const uint8_t n = GetU8();
        std::string s(reinterpret_cast<const char*>(&buf[pos]), n);
        pos += n;
        return s;
    }
};
} // namespace

DecodedPskReporterPacket DecodePskReporterPacketForTest(const std::vector<uint8_t>& packet) {
    DecodedPskReporterPacket result;
    Reader r{packet};
    if (!r.HasBytes(16)) return result;
    if (r.GetU16BE() != 0x000A) return result;
    const uint16_t declaredLen = r.GetU16BE();
    if (declaredLen != packet.size()) return result;
    r.GetU32BE(); // export time - not round-tripped into the result, the caller already knows what it sent
    r.GetU32BE(); // sequence number
    r.GetU32BE(); // session id

    // Rx template set (fixed 44 bytes - skip and sanity-check its own length).
    if (!r.HasBytes(4)) return result;
    if (r.GetU16BE() != 0x0003) return result;
    const uint16_t rxTemplateLen = r.GetU16BE();
    if (rxTemplateLen != 44) return result;
    r.pos += rxTemplateLen - 4; // already consumed the 4-byte set header

    // Tx template set (fixed 60 bytes).
    if (!r.HasBytes(4)) return result;
    if (r.GetU16BE() != 0x0002) return result;
    const uint16_t txTemplateLen = r.GetU16BE();
    if (txTemplateLen != 60) return result;
    r.pos += txTemplateLen - 4;

    // Rx data record.
    if (!r.HasBytes(4)) return result;
    if (r.GetU16BE() != kRxTemplateId) return result;
    const uint16_t rxDataLen = r.GetU16BE();
    const size_t rxDataEnd = r.pos - 4 + rxDataLen;
    result.receiverCall = r.GetLenStr();
    result.receiverGrid = r.GetLenStr();
    result.decodingSoftware = r.GetLenStr();
    r.GetLenStr(); // antennaInformation - not round-tripped, this module never sends a nonempty one
    r.pos = rxDataEnd; // skip the trailing padding rather than assuming its exact width

    // Tx data record - loop reading spots until 2 bytes of padding remain.
    if (!r.HasBytes(4)) return result;
    if (r.GetU16BE() != kTxTemplateId) return result;
    const uint16_t txDataLen = r.GetU16BE();
    const size_t txDataEnd = r.pos - 4 + txDataLen;
    while (txDataEnd - r.pos > 2) {
        DecodedPskReporterSpot spot;
        spot.call = r.GetLenStr();
        spot.frequencyHz = r.GetU32BE();
        spot.snrDb = static_cast<int8_t>(r.GetU8());
        spot.mode = r.GetLenStr();
        spot.grid = r.GetLenStr();
        r.GetU8(); // informationSource
        spot.flowStartUnixSeconds = r.GetU32BE();
        result.spots.push_back(std::move(spot));
    }

    result.valid = true;
    return result;
}

} // namespace hl2::gui
