#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <cmath>
#include <numbers>
#include <catch2/catch_approx.hpp>
#include <thread>
#include <vector>

#include "hl2/audio/wfm_demod.hpp"
#include "hl2/rtlsdr/receiver.hpp"

using namespace hl2::rtlsdr;

namespace {

std::vector<std::uint8_t> Tone(double hz, std::size_t pairs) {
    std::vector<std::uint8_t> raw(pairs * 2);
    for (std::size_t n = 0; n < pairs; ++n) {
        const double a = 2.0 * std::numbers::pi * hz * static_cast<double>(n) / kSampleRateHz;
        raw[2 * n] = static_cast<std::uint8_t>(std::lround(127.4 + 100.0 * std::cos(a)));
        raw[2 * n + 1] = static_cast<std::uint8_t>(std::lround(127.4 + 100.0 * std::sin(a)));
    }
    return raw;
}

double Level(const std::vector<hl2::protocol2::IqSampleF>& out) {
    double sum = 0.0;
    for (std::size_t i = out.size() / 2; i < out.size(); ++i) sum += std::hypot(out[i].i, out[i].q);
    return sum / static_cast<double>(out.size() - out.size() / 2);
}

// A pretend dongle.
struct Fake {
    static inline std::atomic<bool> cancel{false};
    static inline std::atomic<std::uint32_t> centre{0};
    static inline std::atomic<int> gain{0};
    static Api Make() {
        Api api;
        api.getDeviceCount = [] { return std::uint32_t{1}; };
        api.open = [](void** dev, std::uint32_t) { static int d; *dev = &d; return 0; };
        api.close = [](void*) { return 0; };
        api.setSampleRate = [](void*, std::uint32_t) { return 0; };
        api.setCenterFreq = [](void*, std::uint32_t hz) { centre = hz; return 0; };
        api.setFreqCorrection = [](void*, int) { return 0; };
        api.setTunerGainMode = [](void*, int) { return 0; };
        api.getTunerGains = [](void*, int* gains) {
            if (gains) { gains[0] = 0; gains[1] = 197; gains[2] = 297; }
            return 3;
        };
        api.setTunerGain = [](void*, int g) { gain = g; return 0; };
        api.resetBuffer = [](void*) { cancel = false; return 0; };
        api.readAsync = [](void*, void (*cb)(unsigned char*, std::uint32_t, void*), void* context, std::uint32_t, std::uint32_t bytes) {
            std::vector<unsigned char> block(bytes, 127);
            while (!cancel.load()) {
                cb(block.data(), bytes, context);
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
            return 0;
        };
        api.cancelAsync = [](void*) { cancel = true; return 0; };
        return api;
    }
};

} // namespace

TEST_CASE("RTL-SDR downconverter brings the offset to 0 Hz and rejects what would alias", "[rtlsdr]") {
    Downconverter wanted;
    wanted.SetOffsetHz(300000.0);
    std::vector<hl2::protocol2::IqSampleF> out;
    wanted.Process(Tone(300000.0, 16000), out);
    CHECK(out.size() == 2000);
    CHECK(std::abs(Level(out) - 100.0 / 128.0) < 0.02);

    Downconverter other;
    other.SetOffsetHz(300000.0);
    out.clear();
    other.Process(Tone(300000.0 + 192000.0, 16000), out);
    CHECK(Level(out) < 0.01);
    CHECK_FALSE(other.Overloaded());
}

TEST_CASE("RTL-SDR gain picks the nearest step", "[rtlsdr]") {
    const std::vector<int> gains{0, 197, 297};
    CHECK(NearestGain(gains, 290) == 297);
    CHECK(NearestGain(gains, 150) == 197);
    CHECK(NearestGain({}, 150) == 150);
}

TEST_CASE("RTL-SDR receiver tunes below the wanted frequency, streams and stops", "[rtlsdr]") {
    Receiver receiver(Fake::Make(), {});
    std::string error;
    REQUIRE(receiver.Open(&error));
    receiver.SetFrequencyHz(14074000);
    CHECK(Fake::centre.load() == 14074000 - kOffsetHz);
    receiver.SetAttenuationDb(10);
    CHECK(Fake::gain.load() == 197);
    std::atomic<std::size_t> got{0};
    REQUIRE(receiver.Start([&](const std::vector<hl2::protocol2::IqSampleF>& s) { got += s.size(); }, &error));
    for (int i = 0; i < 500 && got.load() == 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    receiver.Stop();
    CHECK(got.load() > 0);
}

TEST_CASE("RTL-SDR library that is not there is reported", "[rtlsdr]") {
    Api api;
    std::string error;
    CHECK_FALSE(Api::Load("Z:/no/such/rtlsdr.dll", &api, &error));
    CHECK_FALSE(error.empty());
}

TEST_CASE("Broadcast FM demodulator recovers a tone and ignores the signal's strength", "[wfm]") {
    // A 1 kHz tone at full 75 kHz deviation, weak carrier.
    std::vector<float> i(19200), q(19200);
    double phase = 0.0;
    for (std::size_t n = 0; n < i.size(); ++n) {
        phase += 2.0 * std::numbers::pi * 75000.0 / 192000.0 * std::sin(2.0 * std::numbers::pi * 1000.0 * static_cast<double>(n) / 192000.0);
        i[n] = static_cast<float>(0.01 * std::cos(phase));
        q[n] = static_cast<float>(0.01 * std::sin(phase));
    }
    hl2::audio::WfmDemodulator demodulator;
    std::vector<float> audio;
    demodulator.Process(i, q, audio);
    REQUIRE(audio.size() == 4800);
    float peak = 0.0f;
    int crossings = 0;
    for (std::size_t n = 480; n < audio.size(); ++n) {
        peak = std::max(peak, std::abs(audio[n]));
        if ((audio[n] >= 0.0f) != (audio[n - 1] >= 0.0f)) ++crossings;
    }
    CHECK(peak > 0.4f);   // 0.5, less a little for the 50 us de-emphasis
    CHECK(peak < 0.52f);
    CHECK(crossings >= 178);   // 1 kHz over 90 ms
    CHECK(crossings <= 182);
}

TEST_CASE("Broadcast FM stereo keeps left and right apart and stays quiet without a pilot", "[wfm]") {
    for (const bool pilot : {true, false}) {
        hl2::audio::WfmDemodulator demod;
        std::vector<float> i, q, middle, side;
        double phase = 0.0;
        for (int n = 0; n < 192000; ++n) {
            const double t = n / 192000.0;
            const double left = std::sin(2.0 * std::numbers::pi * 1000.0 * t);   // a tone on the left only
            const double wp = 2.0 * std::numbers::pi * 19000.0 * t + 0.7;
            const double mpx = pilot ? 0.45 * left / 2 + 0.09 * std::sin(wp) + 0.45 * left / 2 * std::sin(2.0 * wp) : 0.45 * left;
            phase += 2.0 * std::numbers::pi * 75000.0 * mpx / 192000.0;
            i.push_back(static_cast<float>(std::cos(phase)));
            q.push_back(static_cast<float>(std::sin(phase)));
        }
        demod.Process(i, q, middle, &side);
        REQUIRE(side.size() == middle.size());
        double l = 0.0, r = 0.0;
        for (std::size_t k = middle.size() / 2; k < middle.size(); ++k) {
            l += std::pow(middle[k] + side[k], 2);
            r += std::pow(middle[k] - side[k], 2);
        }
        CHECK(demod.StereoHeard() == pilot);
        if (pilot) CHECK(r < l / 300.0);           // better than 25 dB apart
        else CHECK(r == Catch::Approx(l));
    }
}
