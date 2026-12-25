#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <random>
#include <string>
#include <vector>

#include "hl2/aprs/decoder.hpp"

using Catch::Approx;

TEST_CASE("APRS positions are read in the three usual forms", "[aprs]") {
    const auto plain = hl2::aprs::ReadPosition("APRS", "!5130.00N/00007.50W-Home");
    REQUIRE(plain);
    CHECK(plain->latitude == Approx(51.5));
    CHECK(plain->longitude == Approx(-0.125));
    CHECK(plain->comment == "Home");

    // The examples in the APRS protocol description.
    const auto compressed = hl2::aprs::ReadPosition("APRS", "=/5L!!<*e7>7P[");
    REQUIRE(compressed);
    CHECK(compressed->latitude == Approx(49.5).margin(0.001));
    CHECK(compressed->longitude == Approx(-72.75).margin(0.001));

    const auto micE = hl2::aprs::ReadPosition("S32U6T", "`(_fn\"Oj/");
    REQUIRE(micE);
    CHECK(micE->latitude == Approx(33.0 + 25.64 / 60.0));
    CHECK(micE->longitude == Approx(-(12.0 + 7.74 / 60.0)));

    CHECK_FALSE(hl2::aprs::ReadPosition("APRS", ">just a status"));
    CHECK_FALSE(hl2::aprs::ReadPosition("APRS", "!51xx.00N/00007.50W-"));
}

TEST_CASE("An APRS packet sent as tones on FM is decoded", "[aprs]") {
    std::vector<std::uint8_t> frame;
    const auto address = [&](const std::string& call, int ssid, bool last) {
        for (std::size_t i = 0; i < 6; ++i) frame.push_back(static_cast<std::uint8_t>((i < call.size() ? call[i] : ' ') << 1));
        frame.push_back(static_cast<std::uint8_t>(0x60 | (ssid << 1) | (last ? 1 : 0)));
    };
    address("APRS", 0, false);
    address("N0CALL", 9, false);
    address("WIDE1", 1, true);
    frame.push_back(0x03);
    frame.push_back(0xF0);
    const std::string info = "!5130.00N/00007.50W>Testing ~~~";
    frame.insert(frame.end(), info.begin(), info.end());
    const std::uint16_t crc = hl2::aprs::CheckSum(frame);
    frame.push_back(static_cast<std::uint8_t>(crc & 0xFF));
    frame.push_back(static_cast<std::uint8_t>(crc >> 8));

    std::vector<int> bits;
    const auto flag = [&] { for (int i = 0; i < 8; ++i) bits.push_back((0x7E >> i) & 1); };
    for (int i = 0; i < 30; ++i) flag();
    int ones = 0;
    for (const std::uint8_t byte : frame)
        for (int i = 0; i < 8; ++i) {
            const int bit = (byte >> i) & 1;
            bits.push_back(bit);
            ones = bit ? ones + 1 : 0;
            if (ones == 5) {
                bits.push_back(0);
                ones = 0;
            }
        }
    for (int i = 0; i < 4; ++i) flag();

    std::mt19937 random(1);
    std::uniform_real_distribution<float> noise(-0.02f, 0.02f);
    std::vector<hl2::protocol2::IqSampleF> iq;
    double tonePhase = 0.0, carrierPhase = 0.0;
    bool high = false;
    for (const int bit : bits) {
        if (!bit) high = !high;
        for (int i = 0; i < 160; ++i) {   // 192 kHz / 1200
            tonePhase += 2.0 * std::numbers::pi * (high ? 2200.0 : 1200.0) / 192000.0;
            carrierPhase += 2.0 * std::numbers::pi * 3000.0 * std::sin(tonePhase) / 192000.0;
            iq.push_back({static_cast<float>(0.3 * std::cos(carrierPhase)) + noise(random),
                          static_cast<float>(0.3 * std::sin(carrierPhase)) + noise(random)});
        }
    }

    hl2::aprs::Decoder decoder;
    std::vector<hl2::aprs::Packet> packets;
    decoder.Feed(iq, packets);
    REQUIRE(packets.size() == 1);
    CHECK(packets[0].from == "N0CALL-9");
    CHECK(packets[0].via == "WIDE1-1");
    CHECK(packets[0].info == info);
    REQUIRE(packets[0].position);
    CHECK(packets[0].position->latitude == Approx(51.5));
}
