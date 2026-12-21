#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <string>

#include <asio/ip/address_v4.hpp>
#include <asio/ip/udp.hpp>

// TRX Duo (2nd radio) discovery, real openHPSDR "Protocol 2" wire format -
// see docs/trx_duo/protocol_notes.md for the full research this is built
// from (server source: sdr_receiver_hpsdr2_125M, cross-checked against an
// independent Protocol 2 client implementation). NEVER LIVE-VERIFIED as of
// 2026-09-08 (the user's TRX Duo hasn't been powered on yet during this
// research) - same rigor bar as HermesLite2Info/MetisDiscovery's own real
// hardware-verification history before trusting this against real
// hardware behavior.
//
// STANDING RULE (see docs/trx_duo/README.md /
// a project note): this
// file is deliberately a NEW, separate namespace/library, not an
// extension of hl2::protocol::MetisDiscovery - Protocol 2's wire format
// is genuinely different (no 0xEFFE framing at all, different discovery
// reply layout, different board-identity byte), and even a
// behavior-neutral shared-helper refactor of the existing HL2 discovery
// code would need the same live-HL2-hardware verification bar a real HL2
// change gets - not justified by this file's own, currently-untestable
// needs. Some HL2-side hardening this file deliberately does NOT yet
// replicate (multi-adapter parallel racing, the Windows ICMP/stray-error
// hazard workaround) - MetisDiscovery only grew those from real,
// hardware-found bugs; add them here only if the same real problem shows
// up on the TRX Duo, not preemptively.
namespace trx_duo::protocol {

/// A discovered TRX Duo's identity, from its real Protocol 2 discovery
/// reply. Field names/byte sources match docs/trx_duo/protocol_notes.md's
/// own "Discovery reply" table exactly.
struct TrxDuoInfo {
    std::array<uint8_t, 6> MacAddress{};
    /// Byte 11 of the reply. Real value for this board's stock firmware
    /// is DeviceTypeAngelia (this server reports itself as an "Angelia"
    /// board over Protocol 2, NOT a HERMESLITE-style model byte the way
    /// Protocol 1 does) - see DeviceTypeAngelia's own remarks.
    uint8_t DeviceType = 0;
    /// Byte 12 - openHPSDR protocol version encoding (real Protocol 2
    /// server sets this to a fixed constant, not board-specific).
    uint8_t ProtocolVersion = 0;
    /// Byte 13 - the server's firmware/code version.
    uint8_t SoftwareVersion = 0;
    /// Byte 20 - real receiver (DDC) count this server was built for
    /// (varies by which of the 4 real receiver variants - standard/
    /// narrow/wide/extrawide - is actually running).
    uint8_t NumDdc = 0;
    asio::ip::udp::endpoint ReplyEndpoint;
    /// Byte 4 == 3 (vs. 2 for "available") - another client already has
    /// an active session. Standard Protocol 2 status semantics: clients
    /// check this field before offering the device as connectable.
    bool IsBusy = false;

    [[nodiscard]] std::string MacAddressString() const;
};

class TrxDuoP2Discovery {
public:
    static constexpr uint16_t DiscoveryPort = 1024;

    /// Real, confirmed board-type byte for this hardware's stock Protocol
    /// 2 firmware (docs/trx_duo/protocol_notes.md's own "Discovery reply"
    /// table; the standard Protocol 2 board-type code for the Angelia class). A
    /// genuinely different TRX Duo firmware build could in principle
    /// report something else - this is what to expect from the specific
    /// firmware this research was done against, not a protocol constant.
    static constexpr uint8_t DeviceTypeAngelia = 3;

    /// Broadcasts a real Protocol 2 discovery request (60 bytes, sequence
    /// zeroed, byte 4 = 0x02, rest padding - see TryParseReply's own
    /// remarks and protocol_notes.md for why this does NOT reuse
    /// MetisDiscovery's 0xEFFE-prefixed request) and waits up to timeout
    /// for the first valid reply. Returns nullopt on timeout - caller
    /// should retry, not assume "no radio". Blocking (runs its own local
    /// io_context), same calling convention as MetisDiscovery::Discover.
    [[nodiscard]] static std::optional<TrxDuoInfo> Discover(
        std::optional<asio::ip::address_v4> localInterface = std::nullopt,
        std::chrono::milliseconds timeout = std::chrono::milliseconds(2000));

    /// Exposed for unit testing (pure, deterministic) - see this file's
    /// own .cpp for the exact byte layout this checks/decodes, sourced
    /// from docs/trx_duo/protocol_notes.md's "Discovery reply" table.
    [[nodiscard]] static std::optional<TrxDuoInfo> TryParseReply(
        std::span<const uint8_t> buffer, const asio::ip::udp::endpoint& from);
};

} // namespace trx_duo::protocol
