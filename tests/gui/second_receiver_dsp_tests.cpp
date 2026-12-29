#include <algorithm>
#include <cmath>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "second_receiver_dsp.hpp"

using hl2::gui::SecondReceiverDsp;

namespace {
// A carrier `offsetHz` from the tuned frequency, the textbook way round, as a USB receiver sends it.
std::vector<hl2::protocol2::IqSampleF> Carrier(double offsetHz, int count) {
    std::vector<hl2::protocol2::IqSampleF> out(static_cast<std::size_t>(count));
    for (int n = 0; n < count; ++n) {
        const double a = 2.0 * 3.14159265358979323846 * offsetHz * n / SecondReceiverDsp::kWireRateHz;
        out[static_cast<std::size_t>(n)].i = static_cast<float>(0.01 * std::cos(a));
        out[static_cast<std::size_t>(n)].q = static_cast<float>(0.01 * std::sin(a));
    }
    return out;
}

double SignalAfter(SecondReceiverDsp& dsp, double offsetHz) {
    std::vector<float> audio;
    const auto carrier = Carrier(offsetHz, SecondReceiverDsp::kBlock);
    for (int i = 0; i < 40; ++i) dsp.Push(carrier, audio);
    return dsp.SignalDb();
}
} // namespace

TEST_CASE("Second receiver: a signal above the dial is heard in USB and not in LSB", "[secondrx]") {
    SecondReceiverDsp dsp;
    dsp.SetMode(hl2::wdsp::RxMode::Usb, 300.0, 2700.0);
    const double usb = SignalAfter(dsp, 1500.0);
    dsp.SetMode(hl2::wdsp::RxMode::Lsb, -2700.0, -300.0);
    const double lsb = SignalAfter(dsp, 1500.0);
    CHECK(usb > lsb + 30.0);
}

TEST_CASE("Second receiver: gives 48 kHz sound and shows a signal on the right side of the spectrum", "[secondrx]") {
    SecondReceiverDsp dsp;
    std::vector<float> audio;
    const auto carrier = Carrier(48000.0, SecondReceiverDsp::kBlock);   // half way from the middle to the top
    std::vector<float> db;
    double low = 0.0, high = 0.0;
    bool drawn = false;
    for (int i = 0; i < 40; ++i) {
        dsp.Push(carrier, audio);
        drawn = dsp.Spectrum(db, low, high) || drawn;
    }
    CHECK(audio.size() == 40u * SecondReceiverDsp::kBlock / 4);
    REQUIRE(drawn);
    const auto peak = std::max_element(db.begin(), db.end()) - db.begin();
    const double at = low + (high - low) * static_cast<double>(peak) / static_cast<double>(db.size() - 1);
    CHECK(std::abs(at - 48000.0) < 1000.0);
}

TEST_CASE("Second receiver: broadcast FM is demodulated to sound", "[secondrx]") {
    SecondReceiverDsp dsp;
    dsp.SetWideFm(true);
    // A carrier swung 50 kHz either side, 1000 times a second.
    std::vector<hl2::protocol2::IqSampleF> station(8 * SecondReceiverDsp::kBlock);
    double phase = 0.0;
    for (std::size_t n = 0; n < station.size(); ++n) {
        phase += 2.0 * 3.14159265358979323846 * 50000.0 * std::sin(2.0 * 3.14159265358979323846 * 1000.0 * n / 192000.0) / 192000.0;
        station[n].i = static_cast<float>(0.1 * std::cos(phase));
        station[n].q = static_cast<float>(0.1 * std::sin(phase));
    }
    std::vector<float> audio;
    dsp.Push(station, audio);
    REQUIRE(audio.size() == 2u * SecondReceiverDsp::kBlock);
    float peak = 0.0f;
    for (std::size_t n = audio.size() / 2; n < audio.size(); ++n) peak = std::max(peak, std::abs(audio[n]));
    CHECK(peak > 0.2f);
    CHECK(peak < 0.5f);
}
