#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>
#include <complex>
#include <numbers>
#include <random>
#include <vector>

#include "hl2/rx888/receiver.hpp"
#include "hl2/rx888/ddc.hpp"
#include "hl2/rx888/protocol.hpp"

using namespace hl2::rx888;

namespace {

std::vector<std::int16_t> Tone(double fs, double hz, double amplitude, size_t n, size_t start = 0) {
    std::vector<std::int16_t> x(n);
    for (size_t i = 0; i < n; ++i) {
        const double phase = 2.0 * std::numbers::pi * hz * static_cast<double>(start + i) / fs;
        x[i] = static_cast<std::int16_t>(std::lround(amplitude * 32767.0 * std::cos(std::fmod(phase, 2.0 * std::numbers::pi))));
    }
    return x;
}

// Magnitude of the output's component at `hz` (Goertzel-style single-bin DFT) over the settled part of the output.
double BinMagnitude(const std::vector<hl2::protocol2::IqSampleF>& y, double hz, size_t skip) {
    std::complex<double> acc = 0;
    const size_t n = y.size() - skip;
    for (size_t i = 0; i < n; ++i) {
        const double a = -2.0 * std::numbers::pi * hz * static_cast<double>(i + skip) / kOutputRateHz;
        acc += std::complex<double>(y[i + skip].i, y[i + skip].q) * std::complex<double>(std::cos(a), std::sin(a));
    }
    return std::abs(acc) / static_cast<double>(n);
}

std::vector<hl2::protocol2::IqSampleF> Run(Ddc& ddc, const std::vector<std::int16_t>& x) {
    std::vector<hl2::protocol2::IqSampleF> y;
    for (size_t i = 0; i < x.size(); i += 8192) ddc.Process(std::span<const std::int16_t>(x).subspan(i, std::min<size_t>(8192, x.size() - i)), y);
    return y;
}

} // namespace

TEST_CASE("RX-888 DDC plans", "[rx888]") {
    const auto p64 = MakeDdcPlan(64512000);
    REQUIRE(p64.has_value());
    CHECK(p64->stages == std::vector<int>{8, 7, 6});
    const auto p128 = MakeDdcPlan(129024000);
    REQUIRE(p128.has_value());
    int product = 1;
    for (int s : p128->stages) product *= s;
    CHECK(product == 672);
    CHECK(!MakeDdcPlan(64000000).has_value());   // not a multiple of 192 kHz
    CHECK(!MakeDdcPlan(192000 * 7).has_value());   // not a multiple of 8
}

TEST_CASE("RX-888 low-pass design meets its mask", "[rx888]") {
    const auto h = DesignLowPass(1152000.0, 85000.0, 107000.0, 85.0);
    double dc = 0;
    for (float v : h) dc += v;
    CHECK(std::abs(dc - 1.0) < 1e-4);
    auto response = [&](double hz) {
        std::complex<double> acc = 0;
        for (size_t n = 0; n < h.size(); ++n) acc += static_cast<double>(h[n]) * std::polar(1.0, -2.0 * std::numbers::pi * hz / 1152000.0 * static_cast<double>(n));
        return 20.0 * std::log10(std::abs(acc));
    };
    CHECK(std::abs(response(60000.0)) < 0.05);
    CHECK(std::abs(response(85000.0)) < 0.2);
    CHECK(response(107000.0) < -75.0);
    CHECK(response(300000.0) < -80.0);
}

TEST_CASE("RX-888 DDC tunes a tone to the right offset with unity gain", "[rx888]") {
    const double fs = 64512000.0;
    const auto plan = MakeDdcPlan(64512000);
    REQUIRE(plan);
    Ddc ddc(*plan);
    ddc.SetTuneHz(14200000.0);
    const auto x = Tone(fs, 14200000.0 + 10000.0, 0.5, 6000000);
    const auto y = Run(ddc, x);
    REQUIRE(y.size() > 17000);
    CHECK(y.size() <= 6000000 / 336 + 1);
    const double at = BinMagnitude(y, 10000.0, 2000);
    CHECK(at > 0.5 * 0.97);   // amplitude 0.5 in, 0.5 out
    CHECK(at < 0.5 * 1.03);
    CHECK(BinMagnitude(y, -10000.0, 2000) < 0.5 * 0.001);   // the signal is above the tuned frequency: positive offset only
    CHECK(ddc.TakePeak() > 16000);
}

TEST_CASE("RX-888 DDC rejects out-of-band signals that would alias in", "[rx888]") {
    const double fs = 64512000.0;
    const auto plan = MakeDdcPlan(64512000);
    REQUIRE(plan);
    // Each of these would land at +10 kHz after decimation if the filters let it through.
    for (double offset : {10000.0 + 192000.0, 10000.0 + 384000.0, 10000.0 + 1152000.0, 10000.0 + 8064000.0, 10000.0 - 8064000.0}) {
        Ddc ddc(*plan);
        ddc.SetTuneHz(14200000.0);
        const auto y = Run(ddc, Tone(fs, 14200000.0 + offset, 0.5, 4000000));
        REQUIRE(y.size() > 11000);
        const double leak = BinMagnitude(y, 10000.0, 2000);
        INFO("offset " << offset << " leak " << 20.0 * std::log10(leak / 0.5 + 1e-12) << " dB");
        CHECK(leak < 0.5 * std::pow(10.0, -70.0 / 20.0));
    }
}

TEST_CASE("RX-888 DDC keeps the oscillator phase when retuned", "[rx888]") {
    const double fs = 64512000.0;
    const auto plan = MakeDdcPlan(64512000);
    REQUIRE(plan);
    Ddc ddc(*plan);
    ddc.SetTuneHz(7100000.0);
    std::vector<hl2::protocol2::IqSampleF> y;
    const auto x1 = Tone(fs, 7110000.0, 0.4, 3000000);
    ddc.Process(x1, y);
    ddc.SetTuneHz(7105000.0);   // the same signal is now at +5 kHz
    const auto x2 = Tone(fs, 7110000.0, 0.4, 3000000, 3000000);
    ddc.Process(x2, y);
    REQUIRE(y.size() > 17000);
    std::vector<hl2::protocol2::IqSampleF> second(y.end() - 6000, y.end());
    CHECK(BinMagnitude(second, 5000.0, 0) > 0.4 * 0.95);
}

TEST_CASE("RX-888 DDC works at the 129 MS/s clock", "[rx888]") {
    const double fs = 129024000.0;
    const auto plan = MakeDdcPlan(129024000);
    REQUIRE(plan);
    Ddc ddc(*plan);
    ddc.SetTuneHz(50000000.0);
    const auto y = Run(ddc, Tone(fs, 50000000.0 - 20000.0, 0.5, 8000000));
    REQUIRE(y.size() > 11000);
    CHECK(BinMagnitude(y, -20000.0, 2000) > 0.5 * 0.97);
}

TEST_CASE("RX-888 DDC runs faster than real time", "[rx888][performance]") {
    const double fs = 64512000.0;
    const auto plan = MakeDdcPlan(64512000);
    REQUIRE(plan);
    Ddc ddc(*plan);
    ddc.SetTuneHz(21300000.0);
    std::mt19937 rng(1);
    std::vector<std::int16_t> noise(1 << 20);
    for (auto& v : noise) v = static_cast<std::int16_t>(static_cast<int>(rng() & 0x3FFF) - 8192);
    std::vector<hl2::protocol2::IqSampleF> y;
    y.reserve(100000);
    const size_t total = 64 * (1 << 20);   // about 67 M samples = one second of the 64.5 MS/s stream
    const auto start = std::chrono::steady_clock::now();
    for (size_t done = 0; done < total; done += noise.size()) {
        y.clear();
        ddc.Process(noise, y);
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    const double realtime = static_cast<double>(total) / fs;
    WARN("RX-888 DDC took " << seconds << " s for " << realtime << " s of data (" << realtime / seconds << "x real time)");
    CHECK(seconds < 3.0 * realtime);   // about 7x faster than real time when the PC is idle; the wide margin keeps a loaded PC from failing the test
}

TEST_CASE("RX-888 DDC clamps the tune frequency and reports its peak", "[rx888]") {
    const auto plan = MakeDdcPlan(64512000);
    REQUIRE(plan);
    Ddc ddc(*plan);
    ddc.SetTuneHz(-5.0);
    CHECK(ddc.TuneHz() == 0.0);
    ddc.SetTuneHz(70000000.0);
    CHECK(ddc.TuneHz() == 64512000 / 2.0);
    ddc.SetTuneHz(14200000.0);
    CHECK(ddc.TuneHz() == 14200000.0);
    std::vector<hl2::protocol2::IqSampleF> out;
    ddc.Process(Tone(64512000.0, 14200000.0, 0.25, 20000), out);
    const int peak = ddc.TakePeak();
    CHECK(peak > 7500);
    CHECK(peak <= 8200);
    CHECK(ddc.TakePeak() == 0);
}

TEST_CASE("RX-888 USB requests", "[rx888]") {
    const auto clk = SetAdcClock(64512000);
    CHECK(clk.request == Request::StartAdcClock);
    CHECK(clk.data == std::vector<std::uint8_t>{0x00, 0x60, 0xD8, 0x03});   // 64512000 = 0x03D86000, little endian
    CHECK(SetAttenuator(99).value == 63);
    CHECK(SetAttenuator(-5).value == 0);
    CHECK(SetAttenuator(10).index == 10);
    CHECK(SetVga(300).value == 255);
    CHECK(SetVga(7).index == 11);
    CHECK(StartStream().request == Request::StartStream);
    CHECK(TestDevice().deviceToHost);
    const auto info = ParseTestDevice({4, 1, 2, 9});
    REQUIRE(info.has_value());
    CHECK(info->hardwareId == 4);
    CHECK(info->firmwareMajor == 1);
    CHECK(!ParseTestDevice({1}).has_value());
}

#include "hl2/rx888/fx3_image.hpp"

namespace {

void PutU32(std::vector<std::uint8_t>& b, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}

// A made-up image in the Cypress layout: two sections, an entry address, and the checksum of the data words.
std::vector<std::uint8_t> MakeImage(bool goodChecksum) {
    std::vector<std::uint8_t> f = {'C', 'Y', 0x1C, 0xB0};
    std::uint32_t sum = 0;
    auto section = [&](std::uint32_t address, std::uint32_t words) {
        PutU32(f, words);
        PutU32(f, address);
        for (std::uint32_t i = 0; i < words; ++i) {
            const std::uint32_t w = 0x01010101u * (i + 1) + address;
            PutU32(f, w);
            sum += w;
        }
    };
    section(0x40003400, 4);
    section(0x40008000, 2000);   // 8000 bytes: more than one 4096-byte chunk
    PutU32(f, 0);
    PutU32(f, 0x40003400);   // entry
    PutU32(f, goodChecksum ? sum : sum + 1);
    return f;
}

} // namespace

TEST_CASE("RX-888 firmware image parses and builds bootloader transfers", "[rx888]") {
    std::string error;
    const auto image = ParseFx3Image(MakeImage(true), &error);
    REQUIRE(image.has_value());
    REQUIRE(image->sections.size() == 2);
    CHECK(image->sections[0].address == 0x40003400);
    CHECK(image->sections[1].data.size() == 8000);
    CHECK(image->entry == 0x40003400);
    const auto transfers = BuildBootTransfers(*image);
    REQUIRE(transfers.size() == 1 + 2 + 1);   // section 1, section 2 in two chunks, the jump
    CHECK(transfers[0].value == 0x3400);
    CHECK(transfers[0].index == 0x4000);
    CHECK(transfers[1].data.size() == 4096);
    CHECK(transfers[2].data.size() == 8000 - 4096);
    CHECK(transfers[2].value == static_cast<std::uint16_t>((0x40008000u + 4096u) & 0xFFFF));
    CHECK(transfers.back().data.empty());
    CHECK(transfers.back().value == 0x3400);
}

TEST_CASE("RX-888 firmware image accepts both firmware-binary type bytes", "[rx888]") {
    for (std::uint8_t type : {std::uint8_t{0xB0}, std::uint8_t{0xB2}}) {
        auto image = MakeImage(true);
        image[3] = type;
        CHECK(ParseFx3Image(image).has_value());
    }
    auto other = MakeImage(true);
    other[3] = 0xB1;
    std::string error;
    CHECK(!ParseFx3Image(other, &error).has_value());
    CHECK(error.find("177") != std::string::npos);   // the type byte is named in the message
}

TEST_CASE("RX-888 firmware image rejects bad files", "[rx888]") {
    std::string error;
    CHECK(!ParseFx3Image(MakeImage(false), &error).has_value());
    CHECK(error.find("checksum") != std::string::npos);
    auto notCy = MakeImage(true);
    notCy[0] = 'X';
    CHECK(!ParseFx3Image(notCy, &error).has_value());
    auto truncated = MakeImage(true);
    truncated.resize(40);
    CHECK(!ParseFx3Image(truncated, &error).has_value());
    CHECK(!ParseFx3Image(std::vector<std::uint8_t>{}, &error).has_value());
}

#include "hl2/rx888/usb_device.hpp"

TEST_CASE("RX-888 USB enumeration runs without a device", "[rx888]") {
    const auto devices = UsbDevice::Enumerate();   // nothing is plugged in on the development PC; this must simply not crash
    for (const auto& d : devices) CHECK(!d.path.empty());
    UsbDevice device;
    std::string error;
    CHECK(!device.IsOpen());
    CHECK(!device.Control(TestDevice(), nullptr, &error));
    CHECK(!device.StartStreaming([](std::span<const std::int16_t>) {}, &error));
}

TEST_CASE("RX-888 pipeline delivers equal batches for two receivers and reports overload", "[rx888]") {
    using namespace hl2::rx888;
    Pipeline pipeline(static_cast<int>(kAdcClock64M));
    std::atomic<std::size_t> first{0}, second{0};
    std::atomic<int> overloads{0};
    pipeline.OnOverloadChanged([&](bool on) { if (on) ++overloads; });
    pipeline.SetFrequencyHz(0, 7'000'000.0);
    REQUIRE(pipeline.Start(2, [&](const Pipeline::Batch& batch) {
        first += batch.at(0).size();
        second += batch.at(1).size();
    }));
    const std::vector<std::int16_t> loud(336 * 100, std::int16_t{32700});
    pipeline.Push(loud);
    for (int i = 0; i < 500 && first.load() == 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    pipeline.Stop();
    CHECK(first.load() == 100);
    CHECK(second.load() == 100);
    CHECK(overloads.load() == 1);
}

TEST_CASE("RX-888 pipeline refuses a clock it has no plan for", "[rx888]") {
    hl2::rx888::Pipeline pipeline(48'000'000);
    CHECK_FALSE(pipeline.Start(1, {}));
}
