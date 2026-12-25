#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <random>

#include "hl2/sonde/rs41.hpp"

namespace {

// A frame as the sonde would build it: a balloon 12 km over Northern Ireland, climbing at 5 m/s and drifting east at 20 m/s.
std::vector<std::uint8_t> Frame() {
    namespace rs41 = hl2::sonde::rs41;
    std::vector<std::uint8_t> f(rs41::kShortFrame, 0);
    for (std::size_t n = 0; n < 8; ++n) f[n] = static_cast<std::uint8_t>(rs41::kHeader[n] ^ rs41::kMask[n]);
    f[rs41::kTypeAt] = 0x0F;
    const auto block = [&f](std::size_t at, std::uint8_t id, const std::vector<std::uint8_t>& data) {
        f[at] = id;
        f[at + 1] = static_cast<std::uint8_t>(data.size());
        std::copy(data.begin(), data.end(), f.begin() + static_cast<std::ptrdiff_t>(at) + 2);
        const std::uint16_t crc = rs41::Crc(data);
        f[at + 2 + data.size()] = static_cast<std::uint8_t>(crc);
        f[at + 3 + data.size()] = static_cast<std::uint8_t>(crc >> 8);
    };
    std::vector<std::uint8_t> status(0x28, 0);
    status[0] = 0x39;
    status[1] = 0x05;   // frame 1337
    const char* serial = "T1234567";
    for (int n = 0; n < 8; ++n) status[static_cast<std::size_t>(2 + n)] = static_cast<std::uint8_t>(serial[n]);
    status[10] = 29;
    block(0x39, 0x79, status);

    constexpr double pi = std::numbers::pi, lat = 54.5 * pi / 180, lon = -6.33 * pi / 180, height = 12000;
    constexpr double a = 6378137.0, e2 = 6.69437999014e-3;
    const double n = a / std::sqrt(1 - e2 * std::sin(lat) * std::sin(lat));
    const double position[3] = {(n + height) * std::cos(lat) * std::cos(lon), (n + height) * std::cos(lat) * std::sin(lon),
                                (n * (1 - e2) + height) * std::sin(lat)};
    const double east[3] = {-std::sin(lon), std::cos(lon), 0};
    const double up[3] = {std::cos(lat) * std::cos(lon), std::cos(lat) * std::sin(lon), std::sin(lat)};
    std::vector<std::uint8_t> gps(0x15, 0);
    for (int k = 0; k < 3; ++k) {
        const auto cm = static_cast<std::uint32_t>(static_cast<std::int32_t>(std::lround(position[k] * 100)));
        const auto speed = static_cast<std::uint16_t>(static_cast<std::int16_t>(std::lround((20 * east[k] + 5 * up[k]) * 100)));
        for (int b = 0; b < 4; ++b) gps[static_cast<std::size_t>(4 * k + b)] = static_cast<std::uint8_t>(cm >> (8 * b));
        for (int b = 0; b < 2; ++b) gps[static_cast<std::size_t>(12 + 2 * k + b)] = static_cast<std::uint8_t>(speed >> (8 * b));
    }
    gps[18] = 9;
    block(0x112, 0x7B, gps);
    return f;
}

// The frame on air: a 0101 lead-in, then the masked bytes lowest bit first, as I/Q at 192 kHz, off frequency and with some noise.
std::vector<hl2::protocol2::IqSampleF> OnAir(const std::vector<std::uint8_t>& frame, double offsetHz, bool upsideDown) {
    std::vector<int> bits;
    for (int n = 0; n < 2000; ++n) bits.push_back(n % 2);
    for (std::size_t n = 0; n < frame.size(); ++n)
        for (int b = 0; b < 8; ++b) bits.push_back(((frame[n] ^ hl2::sonde::rs41::kMask[n % 64]) >> b) & 1);
    for (int n = 0; n < 200; ++n) bits.push_back(n % 2);
    std::mt19937 random(7);
    std::normal_distribution<float> noise(0.0f, 0.05f);
    std::vector<hl2::protocol2::IqSampleF> iq;
    double phase = 0;
    for (const int bit : bits) {
        const double hz = offsetHz + (bit != (upsideDown ? 1 : 0) ? 2400.0 : -2400.0);
        for (int s = 0; s < 40; ++s) {
            phase += 2 * std::numbers::pi * hz / 192000.0;
            iq.push_back({static_cast<float>(0.3 * std::cos(phase)) + noise(random), static_cast<float>(0.3 * std::sin(phase)) + noise(random)});
        }
    }
    return iq;
}

} // namespace

TEST_CASE("RS41 checksum is the usual CCITT one", "[sonde]") {
    const std::uint8_t digits[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    CHECK(hl2::sonde::rs41::Crc(digits) == 0x29B1);
}

TEST_CASE("An RS41 frame off the air gives the balloon's serial number, place and speed", "[sonde]") {
    for (const bool upsideDown : {false, true}) {
        hl2::sonde::Rs41Decoder decoder;
        std::vector<hl2::sonde::Report> reports;
        decoder.Feed(OnAir(Frame(), 3000.0, upsideDown), reports);
        REQUIRE(reports.size() == 1);
        const auto& r = reports.front();
        CHECK(r.serial == "T1234567");
        CHECK(r.frame == 1337);
        CHECK(r.batteryV == Catch::Approx(2.9));
        REQUIRE(r.hasPosition);
        CHECK(r.latitude == Catch::Approx(54.5).margin(1e-5));
        CHECK(r.longitude == Catch::Approx(-6.33).margin(1e-5));
        CHECK(r.altitudeM == Catch::Approx(12000).margin(1));
        CHECK(r.climbMs == Catch::Approx(5).margin(0.05));
        CHECK(r.speedMs == Catch::Approx(20).margin(0.05));
        CHECK(r.headingDeg == Catch::Approx(90).margin(0.2));
        CHECK(r.satellites == 9);
    }
}

TEST_CASE("A damaged RS41 status block is not believed, and noise gives nothing", "[sonde]") {
    auto frame = Frame();
    frame[0x40] ^= 0x01;   // inside the serial number
    hl2::sonde::Rs41Decoder decoder;
    std::vector<hl2::sonde::Report> reports;
    decoder.Feed(OnAir(frame, 0.0, false), reports);
    CHECK(reports.empty());

    std::mt19937 random(3);
    std::normal_distribution<float> noise(0.0f, 0.2f);
    std::vector<hl2::protocol2::IqSampleF> hiss(192000 * 3);
    for (auto& s : hiss) s = {noise(random), noise(random)};
    decoder.Feed(hiss, reports);
    CHECK(reports.empty());
}
