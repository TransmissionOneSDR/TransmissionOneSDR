#include "hl2/protocol/metis_discovery.hpp"

#ifndef _WIN32
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <bit>
#include <filesystem>
#endif
#include <array>
#include <functional>
#include <iomanip>
#include <sstream>
#include <vector>

#include <algorithm>
#include <asio/io_context.hpp>
#include <asio/steady_timer.hpp>

#ifdef _WIN32
#include <winsock2.h>
#include <mstcpip.h>
#include <iphlpapi.h>
#include <cstring>
#endif

namespace hl2::protocol {

// "Ethernet 2 (Realtek PCIe GbE ...)": the one place the adapter name text is put together.
static std::string JoinAdapterName(const std::string& friendly, const std::string& description) {
    std::string text = friendly.empty() ? description : friendly;
    if (!friendly.empty() && !description.empty()) text += " (" + description + ")";
    return text;
}

std::string HermesLite2Info::AdapterName() const { return JoinAdapterName(AdapterFriendlyName, AdapterDescription); }

std::string HermesLite2Info::AdapterSummary() const {
    std::string text = AdapterName();
    if (text.empty()) return {};
    if (!LocalAddress.is_unspecified()) text += ", " + LocalAddress.to_string();
    return text;
}

std::string NetworkAdapterInfo::Name() const { return JoinAdapterName(FriendlyName, Description); }

std::string NetworkAdapterInfo::Summary() const { return Name() + ", " + Address.to_string(); }

std::string HermesLite2Info::MacAddressString() const {
    std::ostringstream oss;
    for (size_t i = 0; i < MacAddress.size(); i++) {
        if (i > 0) oss << ':';
        oss << std::uppercase << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(MacAddress[i]);
    }
    return oss.str();
}

namespace {

constexpr std::array<uint8_t, 3> DiscoveryHeader = {0xEF, 0xFE, 0x02};

// Disables Windows' own "report a stray ICMP port-unreachable as a socket
// error" behavior for connectionless (UDP) sockets - the real symptom this
// prevents (a broadcast can provoke a
// stray ICMP from an unrelated host on the LAN, which Windows otherwise
// delivers as a receive error unrelated to whether the real radio replies).
// Best-effort only, a try/catch-and-ignore.
void DisableConnectionResetReporting([[maybe_unused]] asio::ip::udp::socket& socket) {
#ifdef _WIN32
    BOOL enable = FALSE;
    DWORD bytesReturned = 0;
    ::WSAIoctl(socket.native_handle(), SIO_UDP_CONNRESET, &enable, sizeof(enable),
        nullptr, 0, &bytesReturned, nullptr, nullptr);
    // Return value deliberately ignored - best-effort hardening, not a
    // correctness dependency (see this project's own receive-loop handling).
#endif
}

// Real bug found 2026-08-06 on a machine with two active adapters (a main
// internet-connected NIC plus a separate direct link to the HL2 on a
// link-local/APIPA address): a broadcast sent from a socket bound to
// INADDR_ANY goes out whichever interface Windows' routing table picks for
// the 255.255.255.255 destination - in practice the DEFAULT-ROUTE adapter
// only, even though the socket is listening on all of them. If the radio
// isn't on that adapter, discovery silently finds nothing despite the radio
// being live and reachable (confirmed via a stale ARP entry for it on the
// OTHER adapter). Sending a SEPARATE broadcast from a socket bound to each
// specific local interface address forces each one out its own real NIC.
//
// Closes the gap this file's own header comment already
// flagged as outstanding. Real hardware-confirmed design point:
// probe every candidate adapter in PARALLEL, not sequentially -
// sequential probing was found to take
// 20-30+ seconds on a machine with several virtual adapters (VPN/WSL/
// Docker etc., common), which just looked like a stuck "Connecting..." UI
// state even though it was working.
std::string NarrowFromWide(const wchar_t* wide) {
#ifdef _WIN32
    if (!wide || !*wide) return {};
    const int length = ::WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
    if (length <= 1) return {};
    std::string out(static_cast<size_t>(length - 1), '\0');
    ::WideCharToMultiByte(CP_UTF8, 0, wide, -1, out.data(), length, nullptr, nullptr);
    return out;
#else
    (void)wide;
    return {};
#endif
}

std::vector<NetworkAdapterInfo> EnumerateAdapters() {
    std::vector<NetworkAdapterInfo> adapters;
#ifdef _WIN32
    ULONG bufLen = 15000;
    std::vector<uint8_t> buffer(bufLen);
    auto* addresses = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data());
    ULONG flags = GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    ULONG ret = GetAdaptersAddresses(AF_INET, flags, nullptr, addresses, &bufLen);
    if (ret == ERROR_BUFFER_OVERFLOW) {
        buffer.resize(bufLen);
        addresses = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buffer.data());
        ret = GetAdaptersAddresses(AF_INET, flags, nullptr, addresses, &bufLen);
    }
    if (ret != NO_ERROR) return adapters;

    for (auto* adapter = addresses; adapter; adapter = adapter->Next) {
        if (adapter->OperStatus != IfOperStatusUp) continue;
        if (adapter->IfType == IF_TYPE_SOFTWARE_LOOPBACK || adapter->IfType == IF_TYPE_TUNNEL) continue;
        for (auto* ua = adapter->FirstUnicastAddress; ua; ua = ua->Next) {
            auto* sockaddr = ua->Address.lpSockaddr;
            if (!sockaddr || sockaddr->sa_family != AF_INET) continue;
            auto* sin = reinterpret_cast<sockaddr_in*>(sockaddr);
            asio::ip::address_v4::bytes_type bytes;
            std::memcpy(bytes.data(), &sin->sin_addr, bytes.size());
            NetworkAdapterInfo info;
            info.Id = adapter->AdapterName ? adapter->AdapterName : "";
            info.FriendlyName = NarrowFromWide(adapter->FriendlyName);
            info.Description = NarrowFromWide(adapter->Description);
            info.Address = asio::ip::address_v4(bytes);
            info.PrefixLength = ua->OnLinkPrefixLength;
            info.IfIndex = adapter->IfIndex;
            info.IsWireless = adapter->IfType == IF_TYPE_IEEE80211;
            adapters.push_back(std::move(info));
            break; // first IPv4 unicast per adapter only
        }
    }
#else
    // Linux: without this list only the default route (often Wi-Fi) is searched, so a radio on its own cable is never found.
    ifaddrs* list = nullptr;
    if (::getifaddrs(&list) != 0) return adapters;
    for (auto* ifa = list; ifa; ifa = ifa->ifa_next) {
        if (!ifa->ifa_addr || ifa->ifa_addr->sa_family != AF_INET) continue;
        if (!(ifa->ifa_flags & IFF_UP) || !(ifa->ifa_flags & IFF_RUNNING) || (ifa->ifa_flags & IFF_LOOPBACK)) continue;
        const std::string name = ifa->ifa_name;
        bool seen = false;
        for (const auto& a : adapters) seen = seen || a.Id == name;
        if (seen) continue; // first IPv4 address per adapter only
        NetworkAdapterInfo info;
        info.Id = name;
        info.FriendlyName = name;
        info.Description = name;
        info.Address = asio::ip::address_v4(ntohl(reinterpret_cast<const sockaddr_in*>(ifa->ifa_addr)->sin_addr.s_addr));
        info.PrefixLength = ifa->ifa_netmask ? std::popcount(reinterpret_cast<const sockaddr_in*>(ifa->ifa_netmask)->sin_addr.s_addr) : 0;
        info.IfIndex = ::if_nametoindex(name.c_str());
        info.IsWireless = std::filesystem::exists("/sys/class/net/" + name + "/wireless");
        adapters.push_back(std::move(info));
    }
    ::freeifaddrs(list);
#endif
    return adapters;
}

// The adapter a reply came in on: the one with the probing socket's own address when a specific interface was probed, otherwise the one whose
// subnet contains the radio's address (the OS default-route probe does not say which adapter it used).
void FillAdapterInfo(HermesLite2Info& info, std::optional<asio::ip::address_v4> probedFrom) {
    const auto adapters = EnumerateAdapters();
    const NetworkAdapterInfo* match = nullptr;
    if (probedFrom) {
        for (const auto& a : adapters) if (a.Address == *probedFrom) { match = &a; break; }
    }
#ifdef _WIN32
    // The default-route probe does not say which adapter it used, and two adapters can share a subnet (or both be link-local): ask Windows which
    // interface it routes to the radio's address through - the one packets to the radio really use.
    if (!match && info.ReplyEndpoint.address().is_v4()) {
        sockaddr_in destination{};
        destination.sin_family = AF_INET;
        const auto bytes = info.ReplyEndpoint.address().to_v4().to_bytes();
        std::memcpy(&destination.sin_addr, bytes.data(), bytes.size());
        DWORD bestIndex = 0;
        if (::GetBestInterfaceEx(reinterpret_cast<sockaddr*>(&destination), &bestIndex) == NO_ERROR) {
            for (const auto& a : adapters) if (a.IfIndex == bestIndex) { match = &a; break; }
        }
    }
#endif
    if (!match && info.ReplyEndpoint.address().is_v4()) {
        const auto radioIp = info.ReplyEndpoint.address().to_v4().to_uint();
        for (const auto& a : adapters) {
            if (a.PrefixLength <= 0 || a.PrefixLength > 32) continue;
            const uint32_t mask = a.PrefixLength == 32 ? 0xFFFFFFFFu : ~(0xFFFFFFFFu >> a.PrefixLength);
            if ((a.Address.to_uint() & mask) == (radioIp & mask)) { match = &a; break; }
        }
    }
    if (match) {
        info.AdapterFriendlyName = match->FriendlyName;
        info.AdapterDescription = match->Description;
        info.LocalAddress = match->Address;
    } else if (probedFrom) {
        info.LocalAddress = *probedFrom;
    }
}

std::vector<asio::ip::address_v4> GetCandidateAdapterAddresses() {
    std::vector<asio::ip::address_v4> candidates;
    for (const auto& a : EnumerateAdapters()) candidates.push_back(a.Address);
    return candidates;
}


// Probes ONE local interface (or the OS's own default-route choice, if
// bindAddress is std::nullopt) for a single discovery reply. This is the
// original single-socket implementation, now shared by both Discover's
// explicit-localInterface fast path AND the "try the default route first"
// preliminary step of the no-interface-given fallback.
std::optional<HermesLite2Info> ProbeOneInterface(
    std::optional<asio::ip::address_v4> bindAddress, std::chrono::milliseconds timeout) {
    asio::io_context io;
    asio::ip::udp::socket socket(io);

    asio::error_code ec;
    socket.open(asio::ip::udp::v4(), ec);
    if (ec) return std::nullopt;

    socket.set_option(asio::socket_base::reuse_address(true), ec);
    socket.set_option(asio::socket_base::broadcast(true), ec);
    DisableConnectionResetReporting(socket);

    // Bound to local port 1024 explicitly (not an OS-assigned ephemeral
    // port) - the HL2's reply targets
    // whatever port we sent from, and many Metis-protocol implementations
    // use 1024 on both ends by convention (also matters for narrowly-scoped
    // firewall rules).
    auto address = bindAddress ? asio::ip::address(*bindAddress) : asio::ip::address(asio::ip::address_v4::any());
    socket.bind(asio::ip::udp::endpoint(address, MetisDiscovery::DiscoveryPort), ec);
    if (ec) return std::nullopt;

    // 63-byte discovery request: 3-byte header + 60 bytes padding.
    std::array<uint8_t, 63> request{};
    std::copy(DiscoveryHeader.begin(), DiscoveryHeader.end(), request.begin());

    asio::ip::udp::endpoint broadcastEndpoint(asio::ip::address_v4::broadcast(), MetisDiscovery::DiscoveryPort);
    socket.send_to(asio::buffer(request), broadcastEndpoint, 0, ec);
    if (ec) return std::nullopt;

    std::optional<HermesLite2Info> result;
    std::array<uint8_t, 256> replyBuffer{}; // real replies are 60 bytes; oversized to detect/reject anything longer
    asio::ip::udp::endpoint senderEndpoint;

    asio::steady_timer timer(io);
    timer.expires_after(timeout);
    timer.async_wait([&](const asio::error_code& timerEc) {
        if (!timerEc) socket.cancel();
    });

    std::function<void()> startReceive = [&]() {
        socket.async_receive_from(asio::buffer(replyBuffer), senderEndpoint,
            [&](const asio::error_code& recvEc, size_t bytesReceived) {
                if (recvEc) {
                    // Cancelled (timeout) or a stray receive error (see
                    // DisableConnectionResetReporting's own remarks for the
                    // Windows ICMP hazard this is a defensive backstop for)
                    // - either way, stop trying once the socket is done.
                    return;
                }

                auto parsed = MetisDiscovery::TryParseReply(
                    std::span<const uint8_t>(replyBuffer.data(), bytesReceived), senderEndpoint);
                if (parsed) {
                    result = parsed;
                    timer.cancel();
                    return;
                }
                // Not a valid Metis reply (LAN noise, or our own echoed
                // request) - keep listening until the overall timeout.
                startReceive();
            });
    };
    startReceive();

    io.run();
    return result;
}

// One socket per candidate adapter, all racing in a SHARED io_context/timer
// - first valid reply wins and stops every other socket immediately (not
// "wait out the full timeout regardless").
std::optional<HermesLite2Info> ProbeAllInterfacesInParallel(
    const std::vector<asio::ip::address_v4>& candidates, std::chrono::milliseconds timeout,
    std::optional<asio::ip::address_v4>& winnerAddress) {
    asio::io_context io;
    std::vector<std::unique_ptr<asio::ip::udp::socket>> sockets;
    std::vector<std::array<uint8_t, 256>> replyBuffers(candidates.size());
    std::vector<asio::ip::udp::endpoint> senderEndpoints(candidates.size());
    // One persistent std::function per candidate, pre-sized (never resized
    // afterward) so each can safely recurse into itself by reference for
    // the lifetime of io.run() - a loop-LOCAL std::function would go out
    // of scope at the end of each loop iteration while async_receive_from
    // still holds a reference into it, a real dangling-reference bug.
    std::vector<std::function<void()>> receivers(candidates.size());

    std::optional<HermesLite2Info> result;
    asio::steady_timer timer(io);
    timer.expires_after(timeout);

    auto stopAll = [&]() {
        timer.cancel();
        for (auto& s : sockets) {
            asio::error_code ignored;
            s->cancel(ignored);
        }
    };
    timer.async_wait([&](const asio::error_code& timerEc) {
        if (!timerEc) stopAll(); // real timeout, not a cancel from an early winner
    });

    std::array<uint8_t, 63> request{};
    std::copy(DiscoveryHeader.begin(), DiscoveryHeader.end(), request.begin());
    asio::ip::udp::endpoint broadcastEndpoint(asio::ip::address_v4::broadcast(), MetisDiscovery::DiscoveryPort);

    for (size_t i = 0; i < candidates.size(); i++) {
        auto socket = std::make_unique<asio::ip::udp::socket>(io);
        asio::error_code ec;
        socket->open(asio::ip::udp::v4(), ec);
        if (ec) continue;
        socket->set_option(asio::socket_base::reuse_address(true), ec);
        socket->set_option(asio::socket_base::broadcast(true), ec);
        DisableConnectionResetReporting(*socket);
        socket->bind(asio::ip::udp::endpoint(candidates[i], MetisDiscovery::DiscoveryPort), ec);
        if (ec) continue; // this specific adapter couldn't bind (address gone since enumeration?) - skip, keep racing the rest
        socket->send_to(asio::buffer(request), broadcastEndpoint, 0, ec);
        if (ec) continue;

        sockets.push_back(std::move(socket));
        auto* socketPtr = sockets.back().get();
        auto* replyBuffer = &replyBuffers[i];
        auto* senderEndpoint = &senderEndpoints[i];
        auto* selfReceive = &receivers[i];

        const asio::ip::address_v4 candidateAddress = candidates[i];
        *selfReceive = [socketPtr, replyBuffer, senderEndpoint, selfReceive, &result, &stopAll, &winnerAddress, candidateAddress]() {
            socketPtr->async_receive_from(
                asio::buffer(*replyBuffer), *senderEndpoint,
                [socketPtr, replyBuffer, senderEndpoint, selfReceive, &result, &stopAll, &winnerAddress, candidateAddress](const asio::error_code& recvEc, size_t bytesReceived) {
                    if (recvEc) return; // cancelled (another winner, or overall timeout) or stray error
                    auto parsed = MetisDiscovery::TryParseReply(
                        std::span<const uint8_t>(replyBuffer->data(), bytesReceived), *senderEndpoint);
                    if (parsed) {
                        if (!result) {
                            result = parsed;
                            winnerAddress = candidateAddress;   // the adapter this reply came in on
                            stopAll();
                        }
                        return;
                    }
                    // Not a valid reply (LAN noise, or our own echoed
                    // request) - keep listening on this socket.
                    (*selfReceive)();
                });
        };
        (*selfReceive)();
    }

    if (sockets.empty()) return std::nullopt;

    io.run();
    return result;
}

} // namespace

std::optional<HermesLite2Info> MetisDiscovery::TryParseReply(
    std::span<const uint8_t> buffer, const asio::ip::udp::endpoint& from) {
    // Confirmed: 60-byte reply, same 0xEF 0xFE 0x02 header, then a 6-byte
    // MAC, then board ID - what's independently hardware-confirmed vs.
    // inferred past FirmwareVersion.
    //
    // The exact 60-byte length check (not >=) is deliberate - a real
    // hardware bug found this the hard way: without it, our own 63-byte
    // broadcast REQUEST (bound to the same port 1024 we listen on) gets
    // received back as if it were a reply, since both share the same
    // 3-byte header.
    if (buffer.size() != 60) return std::nullopt;
    if (buffer[0] != 0xEF || buffer[1] != 0xFE) return std::nullopt;
    // 0x02 = normal reply, 0x03 = valid reply but the radio is busy (in use
    // by another session) - anything else genuinely isn't a discovery reply.
    if (buffer[2] != 0x02 && buffer[2] != 0x03) return std::nullopt;
    bool isBusy = buffer[2] == 0x03;

    HermesLite2Info info;
    std::copy(buffer.begin() + 3, buffer.begin() + 9, info.MacAddress.begin());

    // Byte order per a real 2026-07-20 fix, hardware-confirmed
    // twice over: byte 9 = gateware/firmware version, byte 10 = board ID
    // (previously swapped - see GatewareBuild's own remarks for the
    // "anomalous BoardId 0x4A" story this resolved).
    info.FirmwareVersion = buffer[9];
    info.BoardId = buffer[10];
    info.ReplyEndpoint = from;
    info.IsBusy = isBusy;
    // Byte 19 - a single byte (NOT a 16-bit value spanning 19-20, as
    // originally guessed and then corrected - see GatewareBuild's own
    // remarks there).
    if (buffer.size() > 19) info.GatewareBuild = buffer[19];

    return info;
}

std::optional<HermesLite2Info> MetisDiscovery::Discover(
    std::optional<asio::ip::address_v4> localInterface, std::chrono::milliseconds timeout) {
    if (localInterface) {
        auto found = ProbeOneInterface(localInterface, timeout);
        if (found) FillAdapterInfo(*found, localInterface);
        return found;
    }

    // No specific interface requested - try the OS's own default-route
    // choice first (fast, zero enumeration cost, covers the common single-NIC
    // case unchanged from this function's original behavior), then fall
    // back to racing every real candidate adapter in parallel - see
    // GetCandidateAdapterAddresses's own remarks for why this fallback
    // exists at all.
    auto fast = ProbeOneInterface(std::nullopt, timeout);
    if (fast) {
        FillAdapterInfo(*fast, std::nullopt);
        return fast;
    }

    auto candidates = GetCandidateAdapterAddresses();
    if (candidates.empty()) return std::nullopt;

    // 1500ms per candidate, a real hardware-
    // tuned value - short enough that even several adapters stay well
    // under the fast path's own timeout, since they all race concurrently
    // rather than adding up sequentially.
    std::optional<asio::ip::address_v4> winner;
    auto found = ProbeAllInterfacesInParallel(candidates, std::chrono::milliseconds(1500), winner);
    if (found) FillAdapterInfo(*found, winner);
    return found;
}

std::vector<NetworkAdapterInfo> MetisDiscovery::ListAdapters() { return EnumerateAdapters(); }

} // namespace hl2::protocol
