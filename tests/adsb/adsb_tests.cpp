#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdlib>
#include <string>
#include <vector>

#include "hl2/adsb/decoder.hpp"

using Catch::Approx;

namespace {

// Published example messages (mode-s.org, "The 1090 MHz Riddle").
std::array<std::uint8_t, 14> Frame(const std::string& hex) {
    std::array<std::uint8_t, 14> f{};
    for (std::size_t i = 0; i < 14; ++i) f[i] = static_cast<std::uint8_t>(std::strtoul(hex.substr(i * 2, 2).c_str(), nullptr, 16));
    return f;
}

} // namespace

TEST_CASE("ADS-B decodes the callsign, position and velocity of published messages", "[adsb]") {
    hl2::adsb::Decoder decoder;
    REQUIRE(decoder.Message(Frame("8D4840D6202CC371C32CE0576098"), 1.0));
    REQUIRE(decoder.Message(Frame("8D40621D58C386435CC412692AD6"), 1.0));   // odd first, so the even one gives the fix
    REQUIRE(decoder.Message(Frame("8D40621D58C382D690C8AC2863A7"), 2.0));
    REQUIRE(decoder.Message(Frame("8D485020994409940838175B284F"), 2.0));
    auto broken = Frame("8D4840D6202CC371C32CE0576098");
    broken[6] ^= 0x04;
    CHECK_FALSE(decoder.Message(broken, 2.0));

    const auto list = decoder.Snapshot(3.0);   // in order of ICAO address
    REQUIRE(list.size() == 3);
    CHECK(list[0].icao == 0x40621D);
    REQUIRE(list[0].hasPosition);
    CHECK(list[0].latitude == Approx(52.2572).margin(0.001));
    CHECK(list[0].longitude == Approx(3.91937).margin(0.001));
    CHECK(list[0].altitudeFt == 38000);
    CHECK(list[1].icao == 0x4840D6);
    CHECK(list[1].callsign == "KLM1023");
    CHECK(list[2].speedKt == Approx(159.2).margin(0.5));
    CHECK(list[2].headingDeg == Approx(182.88).margin(0.05));
    CHECK(list[2].verticalFtPerMin == -832);
    CHECK(decoder.Snapshot(100.0).empty());
}

TEST_CASE("ADS-B finds a message in the samples, even across two blocks", "[adsb]") {
    const auto frame = Frame("8D4840D6202CC371C32CE0576098");
    std::vector<hl2::protocol2::IqSampleF> samples(600, {0.01f, 0.0f});
    const auto pulse = [&](std::size_t at) { samples[at] = {0.5f, 0.3f}; };
    constexpr std::size_t kStart = 100;
    for (const std::size_t p : {0u, 2u, 7u, 9u}) pulse(kStart + p);
    for (std::size_t bit = 0; bit < 112; ++bit) pulse(kStart + 16 + bit * 2 + (((frame[bit / 8] >> (7 - bit % 8)) & 1) ? 0 : 1));

    hl2::adsb::Decoder decoder;
    decoder.Feed({samples.data(), 180}, 0.0);
    CHECK(decoder.Messages() == 0);
    decoder.Feed({samples.data() + 180, samples.size() - 180}, 0.0);
    CHECK(decoder.Messages() == 1);
}
