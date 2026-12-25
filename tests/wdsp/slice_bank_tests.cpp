#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <vector>

#include "hl2/wdsp/slice_bank.hpp"

using namespace hl2::wdsp;

namespace {
struct WisdomPreloader {
    WisdomPreloader() { LoadOrCreateWisdom(WDSP_WISDOM_DIR); }
} g_wisdomPreloader;

// Wait for WDSP's DSP thread on every block, so the output does not depend on thread scheduling (see RxChannel::SetBlockForOutputDefault).
struct DeterministicOutput {
    DeterministicOutput() { RxChannel::SetBlockForOutputDefault(true); }
} g_deterministicOutput;

constexpr int kWireRate = 192000;
constexpr int kAudioRate = 48000;
constexpr int kWireBlock = 4096;
constexpr double kMainHz = 7'000'000.0;

// The RMS of the slice's audio while a steady carrier sits `carrierOffsetHz` above RX1's frequency (positive = above), in the I/Q convention RX1 itself uses
// (measured with WDSP: a USB passband with positive edges, as ComputeRxFilterEdges gives, passes I = cos, Q = -sin as a station above the tuned frequency).
double SliceRms(const SliceSettings& settings, double carrierOffsetHz) {
    SliceBank bank(/*firstChannel=*/24, kWireRate, kAudioRate, kWireBlock);
    bank.SetMainFrequency(kMainHz);
    bank.Configure(0, settings);
    IqBuffers in;
    in.I.resize(kWireBlock);
    in.Q.resize(kWireBlock);
    double sumSquares = 0.0;
    size_t count = 0;
    for (int block = 0; block < 40; ++block) {
        for (int s = 0; s < kWireBlock; ++s) {
            const double n = static_cast<double>(static_cast<long long>(block) * kWireBlock + s);
            const double phase = -2.0 * std::numbers::pi * carrierOffsetHz * n / kWireRate;   // the polarity WDSP treats as "above the tuned frequency" (measured: a USB passband passes it with no shift)
            in.I[static_cast<size_t>(s)] = static_cast<float>(0.2 * std::cos(phase));
            in.Q[static_cast<size_t>(s)] = static_cast<float>(0.2 * std::sin(phase));
        }
        std::vector<float> audio(kWireBlock * kAudioRate / kWireRate, 0.0f);
        bank.ProcessAndMix(in, audio);
        if (block < 15) continue;   // let the filters and AGC settle
        for (float v : audio) sumSquares += static_cast<double>(v) * v;
        count += audio.size();
    }
    return std::sqrt(sumSquares / static_cast<double>(count));
}

SliceSettings UsbSliceAt(double frequencyHz) {
    SliceSettings s;
    s.enabled = true;
    s.frequencyHz = frequencyHz;
    s.mode = RxMode::Usb;
    s.filterLowHz = 150.0;
    s.filterHighHz = 2850.0;
    s.volume = 1.0;
    return s;
}
} // namespace

TEST_CASE("SliceBank brings a station away from RX1's frequency into the slice's passband", "[wdsp][slice]") {
    // A carrier 1 kHz above 7.020 MHz is a 1 kHz tone in a USB slice at 7.020 MHz, and nothing in a USB slice at 6.980 MHz: the carrier is 21 kHz above RX1's frequency.
    const double carrier = 21000.0;
    const double onTarget = SliceRms(UsbSliceAt(kMainHz + 20000.0), carrier);
    const double offTarget = SliceRms(UsbSliceAt(kMainHz - 20000.0), carrier);
    REQUIRE(std::isfinite(onTarget));
    REQUIRE(std::isfinite(offTarget));
    CHECK(onTarget > 0.01);
    CHECK(onTarget > 8.0 * offTarget);
}

TEST_CASE("A slice has its own signal reading, and none when off or outside the span", "[wdsp][slice]") {
    hl2::wdsp::SliceBank bank(/*firstChannel=*/24, kWireRate, kAudioRate, kWireBlock);
    CHECK_FALSE(bank.SignalDb(0).has_value());
    bank.SetMainFrequency(14'200'000.0);
    hl2::wdsp::SliceSettings s;
    s.enabled = true;
    s.frequencyHz = 14'210'000.0;
    s.nr = s.nr2 = s.nnr = true;
    bank.Configure(0, s);
    CHECK(bank.SignalDb(0).has_value());
    CHECK_FALSE(bank.SignalDb(1).has_value());
    bank.SetMainFrequency(7'100'000.0);
    CHECK_FALSE(bank.SignalDb(0).has_value());
}

TEST_CASE("SliceBank works for a slice below RX1's frequency too", "[wdsp][slice]") {
    const double carrier = -35000.0 + 1000.0;   // 1 kHz above a slice 35 kHz below RX1
    const double onTarget = SliceRms(UsbSliceAt(kMainHz - 35000.0), carrier);
    const double offTarget = SliceRms(UsbSliceAt(kMainHz + 35000.0), carrier);
    CHECK(onTarget > 0.01);
    CHECK(onTarget > 8.0 * offTarget);
}

TEST_CASE("SliceBank is silent for a slice outside the span and for a disabled slice", "[wdsp][slice]") {
    SliceBank bank(24, kWireRate, kAudioRate, kWireBlock);
    bank.SetMainFrequency(kMainHz);
    CHECK_FALSE(bank.AnyEnabled());
    CHECK(bank.InSpan(kMainHz + 50000.0));
    CHECK_FALSE(bank.InSpan(kMainHz + 120000.0));
    CHECK_FALSE(bank.InSpan(kMainHz - 120000.0));
    CHECK(bank.MaxOffsetHz() < 96000.0);

    SliceSettings away = UsbSliceAt(kMainHz + 150000.0);
    bank.Configure(1, away);
    CHECK(bank.AnyEnabled());
    IqBuffers in;
    in.I.assign(kWireBlock, 0.3f);
    in.Q.assign(kWireBlock, 0.1f);
    std::vector<float> audio(kWireBlock * kAudioRate / kWireRate, 0.0f);
    bank.ProcessAndMix(in, audio);
    for (float v : audio) CHECK(v == 0.0f);   // outside the span: nothing added

    away.enabled = false;
    bank.Configure(1, away);
    CHECK_FALSE(bank.AnyEnabled());
    CHECK(bank.Settings(1).frequencyHz == away.frequencyHz);
    CHECK(bank.Settings(7).frequencyHz == 0.0);   // an index that does not exist
}

