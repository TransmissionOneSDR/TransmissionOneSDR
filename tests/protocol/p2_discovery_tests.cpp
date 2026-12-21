#include <catch2/catch_test_macros.hpp>

#include "trx_duo/protocol/p2_discovery.hpp"

using namespace trx_duo::protocol;

namespace {

asio::ip::udp::endpoint TestEndpoint() {
    return asio::ip::udp::endpoint(asio::ip::address_v4::loopback(), 1024);
}

std::array<uint8_t, 60> MakeValidReply(uint8_t statusByte = 0x02) {
    std::array<uint8_t, 60> reply{};
    // bytes 0-3 stay zero (sequence) - the real discriminator that
    // replaces MetisDiscovery's 0xEFFE header check, see p2_discovery.cpp.
    reply[4] = statusByte;
    // MAC = bytes 5-10.
    for (int i = 0; i < 6; i++) reply[static_cast<size_t>(5 + i)] = static_cast<uint8_t>(0x20 + i);
    reply[11] = TrxDuoP2Discovery::DeviceTypeAngelia;
    reply[12] = 1;  // protocol version
    reply[13] = 0x37; // firmware/software version
    reply[20] = 2;  // NumDdc
    return reply;
}

} // namespace

TEST_CASE("TRX Duo P2 TryParseReply rejects anything that isn't exactly 60 bytes", "[protocol][trx_duo]") {
    std::array<uint8_t, 63> tooLong{}; // our own 60-byte request padded/echoed oddly - guards against misreads
    tooLong[4] = 0x02;
    REQUIRE_FALSE(TrxDuoP2Discovery::TryParseReply(tooLong, TestEndpoint()).has_value());

    std::array<uint8_t, 10> tooShort{};
    REQUIRE_FALSE(TrxDuoP2Discovery::TryParseReply(tooShort, TestEndpoint()).has_value());
}

TEST_CASE("TRX Duo P2 TryParseReply rejects a non-zero sequence", "[protocol][trx_duo]") {
    auto reply = MakeValidReply();
    reply[1] = 0x01; // corrupt the sequence bytes
    REQUIRE_FALSE(TrxDuoP2Discovery::TryParseReply(reply, TestEndpoint()).has_value());
}

TEST_CASE("TRX Duo P2 TryParseReply rejects a status byte that isn't 2 or 3", "[protocol][trx_duo]") {
    auto reply = MakeValidReply();
    reply[4] = 0x99;
    REQUIRE_FALSE(TrxDuoP2Discovery::TryParseReply(reply, TestEndpoint()).has_value());
}

TEST_CASE("TRX Duo P2 TryParseReply accepts a normal (0x02) reply as not busy", "[protocol][trx_duo]") {
    auto reply = MakeValidReply(0x02);
    auto info = TrxDuoP2Discovery::TryParseReply(reply, TestEndpoint());
    REQUIRE(info.has_value());
    REQUIRE(info->IsBusy == false);
}

TEST_CASE("TRX Duo P2 TryParseReply accepts a busy (0x03) reply as busy", "[protocol][trx_duo]") {
    auto reply = MakeValidReply(0x03);
    auto info = TrxDuoP2Discovery::TryParseReply(reply, TestEndpoint());
    REQUIRE(info.has_value());
    REQUIRE(info->IsBusy == true);
}

TEST_CASE("TRX Duo P2 TryParseReply extracts the MAC address in order", "[protocol][trx_duo]") {
    auto reply = MakeValidReply();
    auto info = TrxDuoP2Discovery::TryParseReply(reply, TestEndpoint());
    REQUIRE(info.has_value());
    REQUIRE(info->MacAddress == std::array<uint8_t, 6>{0x20, 0x21, 0x22, 0x23, 0x24, 0x25});
    REQUIRE(info->MacAddressString() == "20:21:22:23:24:25");
}

TEST_CASE("TRX Duo P2 TryParseReply reads DeviceType/ProtocolVersion/SoftwareVersion from bytes 11-13", "[protocol][trx_duo]") {
    auto reply = MakeValidReply();
    auto info = TrxDuoP2Discovery::TryParseReply(reply, TestEndpoint());
    REQUIRE(info.has_value());
    REQUIRE(info->DeviceType == TrxDuoP2Discovery::DeviceTypeAngelia);
    REQUIRE(info->ProtocolVersion == 1);
    REQUIRE(info->SoftwareVersion == 0x37);
}

TEST_CASE("TRX Duo P2 TryParseReply reads NumDdc from byte 20", "[protocol][trx_duo]") {
    auto reply = MakeValidReply();
    auto info = TrxDuoP2Discovery::TryParseReply(reply, TestEndpoint());
    REQUIRE(info.has_value());
    REQUIRE(info->NumDdc == 2);
}
