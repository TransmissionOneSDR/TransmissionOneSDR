#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <vector>

#include <asio/ip/address_v4.hpp>
#include <asio/ip/udp.hpp>

#include "hl2/protocol2/p2_packets.hpp"

// Protocol 2 radio discovery for the Apache Labs ANAN family (2026-10-22). Sends the 60-byte probe from every
// usable adapter (or one chosen adapter) as a broadcast, or straight to a known address, and collects every
// reply until the timeout. Never touches the Hermes Lite 2 discovery code (it only reads the adapter list).
// Per the Thetis network notes: Protocol 2 radios answer a directed probe but not a subnet-directed broadcast;
// Protocol 1 ANANs ignore directed probes (those need the Protocol 1 path, not this).
namespace hl2::protocol2 {

struct DiscoveredRadio {
    DiscoveryReply reply;
    asio::ip::udp::endpoint endpoint;     // where the radio answered from (its address and discovery port)
    asio::ip::address_v4 viaAdapter;      // the local address the probe left from (any when sent directly)
};

class Discovery {
public:
    /// Broadcast on all adapters (or just `onlyAdapter`). `radioPort` is 1024 on real radios; tests use another.
    [[nodiscard]] static std::vector<DiscoveredRadio> Broadcast(std::chrono::milliseconds timeout = std::chrono::milliseconds(1500),
                                                                std::optional<asio::ip::address_v4> onlyAdapter = std::nullopt,
                                                                uint16_t radioPort = kDiscoveryPort,
                                                                asio::ip::address_v4 broadcastAddress = asio::ip::address_v4::broadcast());
    /// Which of several replies to use (2026-10-26): the TRX Duo narrow 48 ksps firmware answers as two virtual radios with different MACs, and the same radio can
    /// answer on more than one adapter. A radio that is not in use by another program wins; ties go to the lowest MAC so the choice is the same every time.
    /// Returns the index into `found`, or -1 when it is empty.
    [[nodiscard]] static int PickRadio(const std::vector<DiscoveredRadio>& found);
    /// A probe straight to a known radio (the way to find one that is remote or on another subnet).
    [[nodiscard]] static std::vector<DiscoveredRadio> Directed(asio::ip::address_v4 radio, uint16_t radioPort = kDiscoveryPort,
                                                               std::chrono::milliseconds timeout = std::chrono::milliseconds(1500));
};

}  // namespace hl2::protocol2
