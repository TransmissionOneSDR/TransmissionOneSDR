#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <numbers>
#include <filesystem>
#include <thread>

#include "hl2/sdrplay/receiver.hpp"

#ifdef HL2_HAVE_SDRPLAY
#include "device.hpp"
#include "fake_api.hpp"
#endif

namespace {
void WaitFor(const std::atomic<std::size_t>& value) {
    for (int n = 0; n < 500 && value.load() == 0; ++n) std::this_thread::sleep_for(std::chrono::milliseconds(10));
}
}

TEST_CASE("SDRplay support that is not installed is reported", "[sdrplay]") {
    hl2::sdrplay::Receiver receiver({}, L"C:\\no-such-folder\\t1-sdrplay-helper.exe");
    std::string error;
    CHECK_FALSE(receiver.Open(&error));
    CHECK(error.find("not installed") != std::string::npos);
}

#ifdef HL2_HAVE_SDRPLAY
TEST_CASE("SDRplay samples come through the helper program", "[sdrplay]") {
    hl2::sdrplay::Receiver receiver({}, std::filesystem::path(HL2_SDRPLAY_FAKE_HELPER).wstring());
    std::string error;
    REQUIRE(receiver.Open(&error));
    receiver.SetFrequencyHz(14074000);
    std::atomic<std::size_t> got{0};
    std::atomic<float> first{0.0f};
    const auto take = [&](const std::vector<hl2::protocol2::IqSampleF>& s) {
        first = s.back().i;
        got += s.size();
    };
    REQUIRE(receiver.Start(take, &error));
    WaitFor(got);
    receiver.SetAttenuationDb(10);
    receiver.Stop();
    const std::size_t atStop = got.load();
    CHECK(atStop >= 256);
    CHECK(std::abs(first.load() - 0.5f) < 0.01f);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(got.load() == atStop);   // nothing after Stop
    got = 0;
    REQUIRE(receiver.Start(take, &error));   // and it can start again
    WaitFor(got);
    CHECK(got.load() > 0);
}

TEST_CASE("SDRplay wide view frames come through the helper while the samples go on", "[sdrplay]") {
    hl2::sdrplay::Receiver receiver({}, std::filesystem::path(HL2_SDRPLAY_FAKE_HELPER).wstring());
    std::string error;
    REQUIRE(receiver.Open(&error));
    receiver.SetFrequencyHz(14074000);
    std::atomic<std::size_t> got{0}, frames{0}, points{0};
    std::atomic<double> centre{0.0};
    receiver.OnWideSpectrum([&](double centreHz, double, const std::vector<float>& db) {
        centre = centreHz;
        points = db.size();
        ++frames;
    });
    REQUIRE(receiver.Start([&](const std::vector<hl2::protocol2::IqSampleF>& s) { got += s.size(); }, &error));
    receiver.SetWideView(true);
    WaitFor(frames);
    CHECK(frames.load() > 0);
    CHECK(points.load() > 3000);
    CHECK(centre.load() == 14074000.0 - t1sdrplay::kOffsetHz);
    got = 0;
    WaitFor(got);
    CHECK(got.load() > 0);
    receiver.Stop();
}

TEST_CASE("SDRplay wide view shows the whole 5 MHz and leaves the listening as it was", "[sdrplay]") {
    const t1sdrplay::Api api = Fake::Make();
    t1sdrplay::Device device({}, &api);
    std::string error;
    REQUIRE(device.Open(&error));
    device.SetFrequencyHz(14074000);
    std::atomic<std::size_t> got{0}, frames{0};
    std::atomic<int> lastI{0}, lastQ{0};
    std::atomic<int> peak{0}, size{0};
    std::atomic<float> peakDb{0.0f};
    device.OnWideSpectrum([&](double, double, const std::vector<float>& db) {
        const auto top = std::max_element(db.begin(), db.end());
        peak = static_cast<int>(top - db.begin());
        peakDb = *top;
        size = static_cast<int>(db.size());
        ++frames;
    });
    REQUIRE(device.Start([&](const std::vector<std::int16_t>& iq) {
        lastI = iq[iq.size() - 2];
        lastQ = iq.back();
        got += iq.size() / 2;
    }, &error));
    device.SetWideView(true);
    CHECK(Fake::dev.fsFreq.fsHz == 6144000.0);
    CHECK(Fake::channel.ctrlParams.decimation.enable == 0);
    CHECK(Fake::channel.tunerParams.bwType == sdrplay_api_BW_5_000);

    std::vector<short> i(32768), q(32768);
    for (std::size_t n = 0; n < i.size(); ++n) {
        const double phase = 2.0 * std::numbers::pi * t1sdrplay::kOffsetHz * static_cast<double>(n) / 6144000.0;
        i[n] = static_cast<short>(std::lround(16000.0 * std::cos(phase)));
        q[n] = static_cast<short>(std::lround(16000.0 * std::sin(phase)));
    }
    Fake::callbacks.StreamACbFn(i.data(), q.data(), nullptr, 32768, 0, Fake::context);
    WaitFor(got);
    CHECK(got.load() == 1024);
    // Brought to 0 Hz at the same strength (the filters' delay turns its phase).
    CHECK(std::abs(std::hypot(lastI.load(), lastQ.load()) - 16000.0) < 100.0);
    CHECK(frames.load() == 1);
    // 150 kHz above the middle, at 1.5 kHz a point, a little over 6 dB below full scale.
    CHECK(std::abs(peak.load() - (size.load() / 2 + 100)) <= 1);
    CHECK(std::abs(peakDb.load() + 6.2f) < 1.6f);

    device.SetWideView(false);
    CHECK(Fake::dev.fsFreq.fsHz == 3072000.0);
    CHECK(Fake::channel.ctrlParams.decimation.decimationFactor == 4);
    CHECK(Fake::channel.tunerParams.bwType == sdrplay_api_BW_0_600);
    device.Stop();
}

TEST_CASE("Only one SDRplay receiver at a time", "[sdrplay]") {
    const auto helper = std::filesystem::path(HL2_SDRPLAY_FAKE_HELPER).wstring();
    hl2::sdrplay::Receiver first({}, helper);
    std::string error;
    REQUIRE(first.Open(&error));
    hl2::sdrplay::Receiver second({}, helper);
    CHECK_FALSE(second.Open(&error));
    CHECK(error.find("already in use") != std::string::npos);
}

TEST_CASE("SDRplay LNA state is held to what the model has at that frequency", "[sdrplay]") {
    using t1sdrplay::UsableLnaState;
    CHECK(UsableLnaState(255, 7.1e6, 9) == 6);    // RSP1A on HF
    CHECK(UsableLnaState(255, 144e6, 9) == 9);
    CHECK(UsableLnaState(2, 14e6, 12) == 8);      // RSP2
    CHECK(UsableLnaState(2, 433e6, 8) == 5);
    CHECK(UsableLnaState(1, 14e6, -1) == 0);
}

TEST_CASE("SDRplay device tunes to one side, shifts the wanted frequency back and leaves the centre spike out", "[sdrplay]") {
    const t1sdrplay::Api api = Fake::Make();
    t1sdrplay::Device device({}, &api);
    std::string error;
    REQUIRE(device.Open(&error));
    device.SetFrequencyHz(14074000);
    std::atomic<std::size_t> got{0};
    std::atomic<int> lastI{0}, lastQ{0};
    REQUIRE(device.Start([&](const std::vector<std::int16_t>& iq) {
        lastI = iq[iq.size() - 2];
        lastQ = iq.back();
        got += iq.size() / 2;
    }, &error));
    CHECK(Fake::dev.fsFreq.fsHz == 3072000.0);
    CHECK(Fake::channel.ctrlParams.decimation.decimationFactor == 4);
    CHECK(Fake::channel.tunerParams.rfFreq.rfHz == 14074000.0 - t1sdrplay::kOffsetHz);
    device.SetAttenuationDb(10);
    CHECK(Fake::channel.tunerParams.gain.gRdB == 50);

    // A signal on the wanted frequency arrives 150 kHz above the RSP's centre and comes out at 0 Hz.
    std::vector<short> i(4096), q(4096);
    for (std::size_t n = 0; n < i.size(); ++n) {
        const double phase = 2.0 * std::numbers::pi * t1sdrplay::kOffsetHz * static_cast<double>(n) / 768000.0;
        i[n] = static_cast<short>(std::lround(16000.0 * std::cos(phase)));
        q[n] = static_cast<short>(std::lround(16000.0 * std::sin(phase)));
    }
    Fake::callbacks.StreamACbFn(i.data(), q.data(), nullptr, 4096, 0, Fake::context);
    WaitFor(got);
    CHECK(got.load() == 1024);
    CHECK(std::abs(lastI.load() - 16000) < 20);
    CHECK(std::abs(lastQ.load()) < 20);

    // The spike at the RSP's own centre does not come through.
    got = 0;
    std::vector<short> spike(4096, 16000), none(4096, 0);
    Fake::callbacks.StreamACbFn(spike.data(), none.data(), nullptr, 4096, 0, Fake::context);
    WaitFor(got);
    device.Stop();
    CHECK(std::abs(lastI.load()) < 20);
    CHECK(std::abs(lastQ.load()) < 20);
}
#endif

TEST_CASE("SDRplay filters go on only away from the band being listened to", "[sdrplay]") {
    t1sdrplay::Settings settings;
    CHECK_FALSE(t1sdrplay::NotchesAt(settings, 7.1e6).fm);
    CHECK_FALSE(t1sdrplay::NotchesAt(settings, 7.1e6).dab);
    settings.fmNotch = settings.dabNotch = true;
    CHECK(t1sdrplay::NotchesAt(settings, 7.1e6).fm);
    CHECK(t1sdrplay::NotchesAt(settings, 7.1e6).dab);
    CHECK_FALSE(t1sdrplay::NotchesAt(settings, 96.4e6).fm);     // FM broadcast
    CHECK(t1sdrplay::NotchesAt(settings, 96.4e6).dab);
    CHECK_FALSE(t1sdrplay::NotchesAt(settings, 229.072e6).dab);   // DAB
    CHECK(t1sdrplay::NotchesAt(settings, 229.072e6).fm);
}
