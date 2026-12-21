#include <catch2/catch_test_macros.hpp>

#include "hl2/protocol/metis_discovery.hpp"

using namespace hl2::protocol;

namespace {

asio::ip::udp::endpoint TestEndpoint() {
    return asio::ip::udp::endpoint(asio::ip::address_v4::loopback(), 1024);
}

std::array<uint8_t, 60> MakeValidReply(uint8_t statusByte = 0x02) {
    std::array<uint8_t, 60> reply{};
    reply[0] = 0xEF;
    reply[1] = 0xFE;
    reply[2] = statusByte;
    // MAC = bytes 3-8.
    for (int i = 0; i < 6; i++) reply[static_cast<size_t>(3 + i)] = static_cast<uint8_t>(0x10 + i);
    reply[9] = 0x4A;  // firmware/gateware version (Milestone 0's real "anomalous" value)
    reply[10] = 0x06; // board ID (the HL2 wiki's documented value)
    reply[19] = 42;   // gateware build
    return reply;
}

} // namespace

TEST_CASE("TryParseReply rejects anything that isn't exactly 60 bytes", "[protocol]") {
    std::array<uint8_t, 63> tooLong{}; // our own 63-byte discovery REQUEST echoed back - a real bug this guards against
    tooLong[0] = 0xEF;
    tooLong[1] = 0xFE;
    tooLong[2] = 0x02;
    REQUIRE_FALSE(MetisDiscovery::TryParseReply(tooLong, TestEndpoint()).has_value());

    std::array<uint8_t, 10> tooShort{};
    REQUIRE_FALSE(MetisDiscovery::TryParseReply(tooShort, TestEndpoint()).has_value());
}

TEST_CASE("TryParseReply rejects a wrong header", "[protocol]") {
    auto reply = MakeValidReply();
    reply[1] = 0x00; // corrupt the header
    REQUIRE_FALSE(MetisDiscovery::TryParseReply(reply, TestEndpoint()).has_value());
}

TEST_CASE("TryParseReply accepts a normal (0x02) reply as not busy", "[protocol]") {
    auto reply = MakeValidReply(0x02);
    auto info = MetisDiscovery::TryParseReply(reply, TestEndpoint());
    REQUIRE(info.has_value());
    REQUIRE(info->IsBusy == false);
}

TEST_CASE("TryParseReply accepts a busy (0x03) reply as busy", "[protocol]") {
    auto reply = MakeValidReply(0x03);
    auto info = MetisDiscovery::TryParseReply(reply, TestEndpoint());
    REQUIRE(info.has_value());
    REQUIRE(info->IsBusy == true);
}

TEST_CASE("TryParseReply extracts the MAC address in order", "[protocol]") {
    auto reply = MakeValidReply();
    auto info = MetisDiscovery::TryParseReply(reply, TestEndpoint());
    REQUIRE(info.has_value());
    REQUIRE(info->MacAddress == std::array<uint8_t, 6>{0x10, 0x11, 0x12, 0x13, 0x14, 0x15});
    REQUIRE(info->MacAddressString() == "10:11:12:13:14:15");
}

TEST_CASE("TryParseReply reads byte 9 as FirmwareVersion and byte 10 as BoardId (the corrected order)", "[protocol]") {
    // Preserves the real 2026-07-20 hardware-verified fix - these were
    // swapped before that fix.
    auto reply = MakeValidReply();
    auto info = MetisDiscovery::TryParseReply(reply, TestEndpoint());
    REQUIRE(info.has_value());
    REQUIRE(info->FirmwareVersion == 0x4A);
    REQUIRE(info->BoardId == 0x06);
}

TEST_CASE("TryParseReply reads GatewareBuild from byte 19 as a single byte", "[protocol]") {
    auto reply = MakeValidReply();
    auto info = MetisDiscovery::TryParseReply(reply, TestEndpoint());
    REQUIRE(info.has_value());
    REQUIRE(info->GatewareBuild.has_value());
    REQUIRE(*info->GatewareBuild == 42);
}

TEST_CASE("NetworkAdapterInfo::Summary names the adapter, its make and model, and the PC's address", "[metis][adapters]") {
    NetworkAdapterInfo a;
    a.FriendlyName = "Ethernet 2";
    a.Description = "Realtek PCIe GbE Family Controller";
    a.Address = asio::ip::make_address_v4("192.168.1.20");
    REQUIRE(a.Summary() == "Ethernet 2 (Realtek PCIe GbE Family Controller), 192.168.1.20");
}

TEST_CASE("HermesLite2Info::AdapterSummary is empty until the adapter is known", "[metis][adapters]") {
    HermesLite2Info info;
    REQUIRE(info.AdapterSummary().empty());
    info.AdapterFriendlyName = "Wi-Fi";
    info.LocalAddress = asio::ip::make_address_v4("10.0.0.5");
    REQUIRE(info.AdapterSummary() == "Wi-Fi, 10.0.0.5");
}

TEST_CASE("ListAdapters reports only usable IPv4 adapters with an address", "[metis][adapters]") {
    for (const auto& adapter : MetisDiscovery::ListAdapters()) {
        REQUIRE_FALSE(adapter.Id.empty());
        REQUIRE_FALSE(adapter.Address.is_unspecified());
        REQUIRE_FALSE(adapter.Address.is_loopback());
        REQUIRE(adapter.PrefixLength >= 0);
        REQUIRE(adapter.PrefixLength <= 32);
    }
}
