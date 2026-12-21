#include "hl2/protocol2/p2_discovery.hpp"

#include <array>
#include <memory>
#include <thread>

#include "hl2/protocol/metis_discovery.hpp"

namespace hl2::protocol2 {

namespace {

std::vector<DiscoveredRadio> Probe(const std::vector<asio::ip::address_v4>& localAddresses, const asio::ip::udp::endpoint& target,
                                   std::chrono::milliseconds timeout) {
    asio::io_context io;
    struct Sock {
        asio::ip::udp::socket socket;
        asio::ip::address_v4 local;
        explicit Sock(asio::io_context& c) : socket(c) {}
    };
    std::vector<std::unique_ptr<Sock>> sockets;
    const auto request = BuildDiscoveryRequest();
    for (const auto& local : localAddresses) {
        auto s = std::make_unique<Sock>(io);
        asio::error_code ec;
        s->socket.open(asio::ip::udp::v4(), ec);
        if (ec) continue;
        s->socket.set_option(asio::socket_base::broadcast(true), ec);
        s->socket.bind(asio::ip::udp::endpoint(local, 0), ec);   // random local port, as the spec allows
        if (ec) continue;
        s->socket.non_blocking(true, ec);
        s->local = local;
        s->socket.send_to(asio::buffer(request), target, 0, ec);
        sockets.push_back(std::move(s));
    }

    std::vector<DiscoveredRadio> found;
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    std::array<uint8_t, 512> buffer{};
    while (std::chrono::steady_clock::now() < deadline) {
        bool any = false;
        for (auto& s : sockets) {
            asio::error_code ec;
            asio::ip::udp::endpoint from;
            const size_t n = s->socket.receive_from(asio::buffer(buffer), from, 0, ec);
            if (ec || n == 0) continue;
            any = true;
            const auto reply = ParseDiscoveryReply(std::span<const uint8_t>(buffer.data(), n));
            if (!reply) continue;   // not a Protocol 2 reply (Protocol 1 traffic, our own echo, noise)
            const bool seen = std::any_of(found.begin(), found.end(), [&](const DiscoveredRadio& r) { return r.reply.mac == reply->mac; });
            if (!seen) found.push_back({*reply, from, s->local});
        }
        if (!any) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return found;
}

}  // namespace

std::vector<DiscoveredRadio> Discovery::Broadcast(std::chrono::milliseconds timeout, std::optional<asio::ip::address_v4> onlyAdapter, uint16_t radioPort,
                                                  asio::ip::address_v4 broadcastAddress) {
    std::vector<asio::ip::address_v4> locals;
    if (onlyAdapter) {
        locals.push_back(*onlyAdapter);
    } else {
        for (const auto& adapter : hl2::protocol::MetisDiscovery::ListAdapters()) locals.push_back(adapter.Address);
        if (locals.empty()) locals.push_back(asio::ip::address_v4::any());
    }
    return Probe(locals, asio::ip::udp::endpoint(broadcastAddress, radioPort), timeout);
}

std::vector<DiscoveredRadio> Discovery::Directed(asio::ip::address_v4 radio, uint16_t radioPort, std::chrono::milliseconds timeout) {
    return Probe({asio::ip::address_v4::any()}, asio::ip::udp::endpoint(radio, radioPort), timeout);
}

int Discovery::PickRadio(const std::vector<DiscoveredRadio>& found) {
    int best = -1;
    for (int i = 0; i < static_cast<int>(found.size()); ++i) {
        if (best < 0) { best = i; continue; }
        const auto& a = found[static_cast<size_t>(i)].reply;
        const auto& b = found[static_cast<size_t>(best)].reply;
        if (a.inUse != b.inUse ? !a.inUse : a.mac < b.mac) best = i;
    }
    return best;
}

}  // namespace hl2::protocol2
