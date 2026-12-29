#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <numbers>
#include <random>
#include <string>
#include <vector>

#include "hl2/vdl2/decoder.hpp"

namespace {

// Reed-Solomon (255,249) parity over GF(256), polynomial 0x187, first root 120: the sending side, only needed here.
std::vector<std::uint8_t> Parity(const std::vector<std::uint8_t>& data) {
    int power[512], log[256] = {};
    for (int i = 0, x = 1; i < 255; ++i) {
        power[i] = power[i + 255] = x;
        log[x] = i;
        x <<= 1;
        if (x & 0x100) x ^= 0x187;
    }
    const auto times = [&](int a, int b) { return a && b ? power[log[a] + log[b]] : 0; };
    std::vector<int> generator{1};   // highest power first
    for (int root = 0; root < 6; ++root) {
        generator.push_back(0);
        for (std::size_t i = generator.size() - 1; i > 0; --i) generator[i] ^= times(generator[i - 1], power[(120 + root) % 255]);
    }
    std::vector<int> rest(6, 0);
    const auto step = [&](int value) {
        const int factor = value ^ rest[0];
        rest.erase(rest.begin());
        rest.push_back(0);
        for (int i = 0; i < 6; ++i) rest[static_cast<std::size_t>(i)] ^= times(generator[static_cast<std::size_t>(i + 1)], factor);
    };
    for (const std::uint8_t v : data) step(v);
    for (std::size_t i = data.size(); i < 249; ++i) step(0);
    return {rest.begin(), rest.end()};
}

} // namespace

TEST_CASE("An ACARS message sent over VDL Mode 2 is decoded", "[vdl2]") {
    // The link frame: two addresses, control, FF FF 01, the ACARS message, check sum.
    std::vector<std::uint8_t> frame = {0x02, 0x04, 0x06, 0x09, 0x10, 0x20, 0x30, 0x21, 0x00, 0xFF, 0xFF, 0x01};
    const std::string acars = std::string("2.G-ABCD") + '\x15' + "H1" + "3" + '\x02' + "M01ABA123HELLO FROM THE TEST" + '\x03' + "xx\x7F";
    frame.insert(frame.end(), acars.begin(), acars.end());
    std::uint16_t crc = 0xFFFF;
    for (const std::uint8_t byte : frame) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) crc = static_cast<std::uint16_t>((crc & 1) ? (crc >> 1) ^ 0x8408 : crc >> 1);
    }
    crc = static_cast<std::uint16_t>(~crc);
    frame.push_back(static_cast<std::uint8_t>(crc & 0xFF));
    frame.push_back(static_cast<std::uint8_t>(crc >> 8));

    std::vector<std::uint8_t> stream = {0, 1, 1, 1, 1, 1, 1, 0};
    int ones = 0;
    for (const std::uint8_t byte : frame)
        for (int i = 0; i < 8; ++i) {
            const std::uint8_t bit = (byte >> i) & 1;
            stream.push_back(bit);
            ones = bit ? ones + 1 : 0;
            if (ones == 5) {
                stream.push_back(0);
                ones = 0;
            }
        }
    for (const std::uint8_t bit : {0, 1, 1, 1, 1, 1, 1, 0}) stream.push_back(bit);

    const auto dataBits = static_cast<std::uint32_t>(stream.size());
    std::vector<std::uint8_t> data((dataBits + 7) / 8, 0);
    for (std::size_t i = 0; i < stream.size(); ++i) data[i / 8] |= static_cast<std::uint8_t>(stream[i] << (i % 8));
    REQUIRE(data.size() >= 31);
    REQUIRE(data.size() < 68);   // one block, four parity octets
    auto parity = Parity(data);
    parity.resize(4);
    data[5] ^= 0x10;   // one wrong octet, to be corrected

    // Header: three reserved bits, the length lowest bit first, five check bits.
    std::uint32_t header = 0;
    for (int i = 0; i < 17; ++i) header |= ((dataBits >> i) & 1u) << (16 - i + 5);
    constexpr std::uint32_t kH[5] = {0b0000000011111111111110000, 0b0011111100001111111101000, 0b1100011100110000111100100,
                                     0b1101101101010011001100010, 0b0110100111100101010100001};
    const std::uint32_t without = header;
    for (int i = 0; i < 5; ++i) header |= (static_cast<std::uint32_t>(std::popcount(without & kH[i])) & 1u) << (4 - i);

    std::vector<std::uint8_t> bits;
    for (int i = 24; i >= 0; --i) bits.push_back((header >> i) & 1u);
    for (const auto* part : {&data, &parity})
        for (const std::uint8_t v : *part)
            for (int i = 0; i < 8; ++i) bits.push_back((v >> i) & 1u);
    std::uint16_t lfsr = 0x6959;
    for (auto& bit : bits) {
        const std::uint16_t scramble = (lfsr ^ (lfsr >> 14)) & 1;
        lfsr = static_cast<std::uint16_t>((lfsr >> 1) | (scramble << 14));
        bit ^= static_cast<std::uint8_t>(scramble);
    }
    while (bits.size() % 3) bits.push_back(0);

    // Preamble phases, then each three bits (Gray coded) as a change of phase in eighths of a turn.
    std::vector<int> phases = {0, 3, -3, 1, 1, 2, 0, 4, -3, 4, -2, 3, 1, -2, -3, 0};
    constexpr int kGray[8] = {0, 1, 3, 2, 6, 7, 5, 4};
    for (std::size_t i = 0; i < bits.size(); i += 3) {
        const int value = bits[i] * 4 + bits[i + 1] * 2 + bits[i + 2];
        phases.push_back(phases.back() + static_cast<int>(std::find(kGray, kGray + 8, value) - kGray));
    }
    for (int i = 0; i < 8; ++i) phases.push_back(phases.back());

    // Raised cosine pulses (roll off 0.6) at 192 kHz, 50 kHz above the centre, with a little noise.
    const double samplesPerSymbol = 192000.0 / 10500.0, pi = std::numbers::pi;
    std::mt19937 random(1);
    std::uniform_real_distribution<float> noise(-0.005f, 0.005f);
    std::vector<hl2::protocol2::IqSampleF> iq;
    const auto count = static_cast<std::size_t>((phases.size() + 40) * samplesPerSymbol);
    for (std::size_t n = 0; n < count; ++n) {
        const double t = n / samplesPerSymbol - 20.0;   // in symbols
        double re = 0.0, im = 0.0;
        for (int k = static_cast<int>(std::floor(t)) - 5; k <= static_cast<int>(std::floor(t)) + 6; ++k) {
            if (k < 0 || k >= static_cast<int>(phases.size())) continue;
            const double x = t - k;
            const double sinc = std::abs(x) < 1e-9 ? 1.0 : std::sin(pi * x) / (pi * x);
            const double d = 1.0 - (1.2 * x) * (1.2 * x);
            const double pulse = sinc * (std::abs(d) < 1e-9 ? pi / 4.0 : std::cos(0.6 * pi * x) / d);
            re += pulse * std::cos(phases[static_cast<std::size_t>(k)] * pi / 4.0);
            im += pulse * std::sin(phases[static_cast<std::size_t>(k)] * pi / 4.0);
        }
        const double carrier = 2.0 * pi * hl2::vdl2::Decoder::kOffsetHz * n / 192000.0;
        iq.push_back({static_cast<float>(0.3 * (re * std::cos(carrier) - im * std::sin(carrier))) + noise(random),
                      static_cast<float>(0.3 * (re * std::sin(carrier) + im * std::cos(carrier))) + noise(random)});
    }

    hl2::vdl2::Decoder decoder;
    std::vector<hl2::acars::Message> messages;
    decoder.Feed(iq, messages);
    CHECK(decoder.Frames() == 1);
    REQUIRE(messages.size() == 1);
    CHECK(messages[0].aircraft.starts_with("G-ABCD"));
    CHECK(messages[0].label == "H1");
    CHECK(messages[0].text == "M01ABA123HELLO FROM THE TEST");
}
