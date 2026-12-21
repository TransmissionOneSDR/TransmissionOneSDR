#pragma once

#include <array>
#include <chrono>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include <asio/ip/address_v4.hpp>
#include <asio/ip/udp.hpp>

// See this file's own
// extensive remarks for the full hardware-verification history (the
// board-ID/firmware-version byte-swap bug, the "our own broadcast echoes
// back to us" bug, the Windows SIO_UDP_CONNRESET stray-ICMP hazard).
// DiscoverAcrossInterfacesAsync's multi-adapter parallel-probe fallback is
// now also ported (2026-08-06, docs/architecture.md item 28) - Discover()
// itself now does both: try the default-route interface first, then race
// every real candidate adapter in parallel if that fails, transparently to
// callers (no new parameter needed).
namespace hl2::protocol {

/// The Hermes Lite 2's discovered identity, from its Metis discovery reply.
/// BoardId/FirmwareVersion in particular had a real byte-swap bug fixed
/// (2026-07-20) that this port preserves the CORRECTED mapping for.
struct HermesLite2Info {
    std::array<uint8_t, 6> MacAddress{};
    uint8_t BoardId = 0;
    uint8_t FirmwareVersion = 0;
    asio::ip::udp::endpoint ReplyEndpoint;
    bool IsBusy = false;
    std::optional<uint8_t> GatewareBuild;

    /// The PC network adapter the radio answered on (2026-10-13, several-adapter PCs): its Windows name (e.g. "Ethernet 2"), its make and
    /// model (e.g. "Realtek PCIe GbE Family Controller") and this PC's own address on it. Empty/unspecified when it could not be worked out.
    std::string AdapterFriendlyName;
    std::string AdapterDescription;
    asio::ip::address_v4 LocalAddress;

    [[nodiscard]] std::string MacAddressString() const;
    /// "Ethernet 2 (Realtek PCIe GbE Family Controller), 192.168.1.20" - or an empty string if the adapter is unknown.
    [[nodiscard]] std::string AdapterSummary() const;
    /// The same without this PC's address, for the diagnostic report (which promises to hold no IP address): "Ethernet 2 (Realtek PCIe GbE ...)".
    [[nodiscard]] std::string AdapterName() const;
};

/// One usable IPv4 network adapter of this PC (up, not loopback or tunnel).
struct NetworkAdapterInfo {
    std::string Id;           // Windows adapter GUID - stable across restarts, unlike the address
    std::string FriendlyName; // "Ethernet", "Wi-Fi", "Ethernet 2"
    std::string Description;  // the card's make and model
    asio::ip::address_v4 Address;
    int PrefixLength = 0;
    unsigned IfIndex = 0;     // Windows interface index, used to ask which adapter the OS routes to the radio through
    bool IsWireless = false;

    [[nodiscard]] std::string Summary() const; // "Ethernet (Realtek PCIe GbE Family Controller), 192.168.1.20"
    [[nodiscard]] std::string Name() const;    // the same without the address: "Ethernet (Realtek PCIe GbE Family Controller)"
};

class MetisDiscovery {
public:
    static constexpr uint16_t DiscoveryPort = 1024;

    /// Broadcasts a discovery packet on the given local interface (or the
    /// default/any interface if not given) and waits up to timeout for the
    /// first valid reply. Returns nullopt on timeout - caller should retry,
    /// not assume "no radio". Blocking (runs its own local io_context) -
    /// call from a background thread once this project has one; no async
    /// framework decision has been made yet for the wider app (see
    /// docs/architecture.md).
    /// Every usable IPv4 adapter on this PC, for the Settings picker and for "no radio found" messages. Empty on non-Windows builds.
    [[nodiscard]] static std::vector<NetworkAdapterInfo> ListAdapters();

    [[nodiscard]] static std::optional<HermesLite2Info> Discover(
        std::optional<asio::ip::address_v4> localInterface = std::nullopt,
        std::chrono::milliseconds timeout = std::chrono::milliseconds(2000));

    /// Exposed for unit testing (pure, deterministic) - see TryParseReply's
    /// own remarks for the exact byte layout this checks/decodes.
    [[nodiscard]] static std::optional<HermesLite2Info> TryParseReply(
        std::span<const uint8_t> buffer, const asio::ip::udp::endpoint& from);
};

} // namespace hl2::protocol
