#include "trx_duo/protocol/p2_discovery.hpp"

#include <array>
#include <functional>
#include <iomanip>
#include <sstream>

#include <asio/io_context.hpp>
#include <asio/steady_timer.hpp>

#ifdef _WIN32
#include <winsock2.h>
#include <mstcpip.h>
#endif

namespace trx_duo::protocol {

std::string TrxDuoInfo::MacAddressString() const {
    std::ostringstream oss;
    for (size_t i = 0; i < MacAddress.size(); i++) {
        if (i > 0) oss << ':';
        oss << std::uppercase << std::hex << std::setw(2) << std::setfill('0') << static_cast<int>(MacAddress[i]);
    }
    return oss.str();
}

namespace {

// Same real Windows gotcha hl2::protocol::MetisDiscovery's own
// DisableConnectionResetReporting works around (a stray ICMP
// port-unreachable from an unrelated LAN host otherwise surfaces as a
// receive error on this connectionless socket, unrelated to whether the
// real TRX Duo replies) - a general UDP-broadcast-on-Windows concern, not
// HL2-specific, so duplicated here rather than shared (see this file's
// own header remarks on why: sharing would mean touching HL2's own
// discovery code, which needs the same live-hardware bar a real HL2
// change gets). Best-effort only, a try/catch-and-ignore in spirit
// (return value deliberately unchecked).
void DisableConnectionResetReporting([[maybe_unused]] asio::ip::udp::socket& socket) {
#ifdef _WIN32
    BOOL enable = FALSE;
    DWORD bytesReturned = 0;
    ::WSAIoctl(socket.native_handle(), SIO_UDP_CONNRESET, &enable, sizeof(enable),
        nullptr, 0, &bytesReturned, nullptr, nullptr);
#endif
}

// Real, confirmed request format - see p2_discovery.hpp's own top-of-file
// remarks and docs/trx_duo/protocol_notes.md's "Discovery request"
// section: NOT 0xEFFE-prefixed like Protocol 1 (this app's own
// MetisDiscovery). Sequence (bytes 0-3) zeroed, byte 4 = 0x02, rest
// zero-padded to 60 bytes total - the standard Protocol 2 discovery
// request, confirmed against the server firmware's own receive-loop
// dispatch.
std::array<uint8_t, 60> BuildDiscoveryRequest() {
    std::array<uint8_t, 60> request{}; // value-initialized to all zero
    request[4] = 0x02;
    return request;
}

// Single-adapter probe, deliberately NOT the multi-NIC parallel-race
// apparatus MetisDiscovery::Discover grew (see p2_discovery.hpp's own
// top-of-file remarks - that complexity came from a real, HL2-specific
// hardware bug found on a two-adapter machine; add the equivalent here
// only if the same real problem shows up on the TRX Duo, not
// preemptively).
std::optional<TrxDuoInfo> ProbeOneInterface(
    std::optional<asio::ip::address_v4> bindAddress, std::chrono::milliseconds timeout) {
    asio::io_context io;
    asio::ip::udp::socket socket(io);

    asio::error_code ec;
    socket.open(asio::ip::udp::v4(), ec);
    if (ec) return std::nullopt;

    socket.set_option(asio::socket_base::reuse_address(true), ec);
    socket.set_option(asio::socket_base::broadcast(true), ec);
    DisableConnectionResetReporting(socket);

    // Bound to local port 1024 explicitly, matching MetisDiscovery's own
    // reasoning - the reply targets whatever port the request came from,
    // and 1024 is the real, confirmed Protocol 2 command port on both
    // ends (docs/trx_duo/protocol_notes.md's own "Ports" table).
    auto address = bindAddress ? asio::ip::address(*bindAddress) : asio::ip::address(asio::ip::address_v4::any());
    socket.bind(asio::ip::udp::endpoint(address, TrxDuoP2Discovery::DiscoveryPort), ec);
    if (ec) return std::nullopt;

    auto request = BuildDiscoveryRequest();
    asio::ip::udp::endpoint broadcastEndpoint(asio::ip::address_v4::broadcast(), TrxDuoP2Discovery::DiscoveryPort);
    socket.send_to(asio::buffer(request), broadcastEndpoint, 0, ec);
    if (ec) return std::nullopt;

    std::optional<TrxDuoInfo> result;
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
                if (recvEc) return; // cancelled (timeout) or a stray receive error - stop trying either way

                auto parsed = TrxDuoP2Discovery::TryParseReply(
                    std::span<const uint8_t>(replyBuffer.data(), bytesReceived), senderEndpoint);
                if (parsed) {
                    result = parsed;
                    timer.cancel();
                    return;
                }
                // Not a valid Protocol 2 reply (LAN noise, our own echoed
                // request, or an unrelated Protocol 1 discovery reply
                // sharing this same broadcast port) - keep listening
                // until the overall timeout.
                startReceive();
            });
    };
    startReceive();

    io.run();
    return result;
}

} // namespace

std::optional<TrxDuoInfo> TrxDuoP2Discovery::TryParseReply(
    std::span<const uint8_t> buffer, const asio::ip::udp::endpoint& from) {
    // Real, confirmed layout - docs/trx_duo/protocol_notes.md's own
    // "Discovery reply" table, cross-checked against an independent
    // client-side parse of the same reply. Exact-length
    // check (not >=), same defensive reasoning as MetisDiscovery's own
    // TryParseReply - guards against misreading an unrelated, differently
    // shaped packet that happens to share this broadcast port.
    if (buffer.size() != 60) return std::nullopt;
    // Real discriminator: sequence bytes 0-3 must be zero, byte 4 must be
    // a real status value (2 = available, 3 = in use) - NOT an 0xEFFE
    // check, this protocol has no such header (see this file's own
    // top-of-file remarks).
    if (buffer[0] != 0 || buffer[1] != 0 || buffer[2] != 0 || buffer[3] != 0) return std::nullopt;
    if (buffer[4] != 2 && buffer[4] != 3) return std::nullopt;

    TrxDuoInfo info;
    info.IsBusy = (buffer[4] == 3);
    std::copy(buffer.begin() + 5, buffer.begin() + 11, info.MacAddress.begin());
    info.DeviceType = buffer[11];
    info.ProtocolVersion = buffer[12];
    info.SoftwareVersion = buffer[13];
    if (buffer.size() > 20) info.NumDdc = buffer[20];
    info.ReplyEndpoint = from;

    return info;
}

std::optional<TrxDuoInfo> TrxDuoP2Discovery::Discover(
    std::optional<asio::ip::address_v4> localInterface, std::chrono::milliseconds timeout) {
    // Single-adapter only for now - see ProbeOneInterface's own remarks
    // on why the multi-NIC racing MetisDiscovery grew isn't replicated
    // here yet.
    return ProbeOneInterface(localInterface, timeout);
}

} // namespace trx_duo::protocol
