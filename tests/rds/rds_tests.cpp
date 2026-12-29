#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <vector>

#include "hl2/rds/decoder.hpp"

namespace {

// One group as its 104 bits.
void Group(std::vector<int>& bits, std::uint16_t a, std::uint16_t b, std::uint16_t c, std::uint16_t d) {
    const std::uint16_t data[4] = {a, b, c, d};
    const std::uint16_t offset[4] = {0x0FC, 0x198, 0x168, 0x1B4};
    for (int k = 0; k < 4; ++k) {
        const std::uint32_t block = (static_cast<std::uint32_t>(data[k]) << 10) | (hl2::rds::CheckBits(data[k]) ^ offset[k]);
        for (int i = 25; i >= 0; --i) bits.push_back((block >> i) & 1);
    }
}

std::uint16_t Two(char x, char y) { return static_cast<std::uint16_t>((x << 8) | y); }

} // namespace

TEST_CASE("RDS reads the station name and radio text from the FM baseband", "[rds]") {
    std::vector<int> bits;
    const char name[] = "TEST  FM";
    for (int repeat = 0; repeat < 8; ++repeat) {
        for (int s = 0; s < 4; ++s) Group(bits, 0xC201, static_cast<std::uint16_t>(s), 0xE0E0, Two(name[s * 2], name[s * 2 + 1]));
        Group(bits, 0xC201, 0x2000, Two('H', 'e'), Two('l', 'l'));
        Group(bits, 0xC201, 0x2001, Two('o', '\r'), Two(' ', ' '));
    }

    hl2::rds::Decoder decoder;
    bool encoded = false;   // differential
    const double carrierPhase = 1.1;
    std::size_t n = 0;
    for (std::size_t i = 0; i < bits.size(); ++i) {
        encoded ^= bits[i] != 0;
        for (; static_cast<double>(n) < (static_cast<double>(i) + 1.0) * 192000.0 / 1187.5; ++n) {
            const double within = static_cast<double>(n) * 1187.5 / 192000.0 - static_cast<double>(i);
            const double symbol = (encoded ? 1.0 : -1.0) * (within < 0.5 ? 1.0 : -1.0);
            const double t = static_cast<double>(n) / 192000.0;
            const double mpx = 0.4 * std::sin(2.0 * std::numbers::pi * 1000.0 * t) + 0.09 * std::sin(2.0 * std::numbers::pi * 19000.0 * t) +
                               0.05 * symbol * std::cos(2.0 * std::numbers::pi * 57000.0 * t + carrierPhase);
            decoder.Process(static_cast<float>(mpx));
        }
    }
    const auto station = decoder.Snapshot();
    CHECK(station.id == 0xC201);
    CHECK(station.name == "TEST  FM");
    CHECK(station.text == "Hello");
    decoder.Reset();
    CHECK(decoder.Snapshot().id == 0);
}
