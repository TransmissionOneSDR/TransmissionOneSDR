#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <random>

#include "hl2/wspr/wspr_message.hpp"
#include "hl2/wspr/wspr_modulator.hpp"
#include "hl2/wspr/wspr_tx.hpp"
#include "wspr_rx_controller.hpp"

using namespace hl2::gui;
using namespace hl2::wspr;

namespace {
// A tiny rendezvous so the test can block (with a timeout) for the
// decode callback, which fires on WsprRxController's own background
// thread - same shape as ft8_rx_controller_tests.cpp's own DecodeWaiter.
struct DecodeWaiter {
    std::mutex mutex;
    std::condition_variable cv;
    bool got = false;
    std::vector<WsprDecode> result;

    void OnDecode(std::vector<WsprDecode> decodes) {
        std::lock_guard lock(mutex);
        got = true;
        result = std::move(decodes);
        cv.notify_one();
    }

    bool WaitFor(int seconds) {
        std::unique_lock lock(mutex);
        return cv.wait_for(lock, std::chrono::seconds(seconds), [this] { return got; });
    }
};
} // namespace

TEST_CASE("WsprRxController decodes a full slot's worth of pushed audio and reports it via the callback",
          "[wspr][gui]") {
    // Constructed with 12000 Hz input so PushAudio's resampler is a no-op,
    // same convention as ft8_rx_controller_tests.cpp's own controller
    // construction.
    WsprRxController controller(12000);
    // Narrow search ranges, centered exactly on the signal this test
    // builds below, to keep this test fast - a production run would use
    // the much wider defaults (see wspr_rx_controller.hpp's own remarks
    // on why a several-second decode is fine against WSPR's 120-second
    // cycle).
    controller.SetFrequencySearchRange(1480.0, 1520.0, 1.0);
    controller.SetTimeSearchWindow(0.2, 0.1);

    DecodeWaiter waiter;
    controller.SetDecodeCallback([&waiter](std::vector<WsprDecode> d) { waiter.OnDecode(std::move(d)); });

    WsprMessage msg;
    msg.callsign = "K1JT";
    msg.locator = "FN20";
    msg.powerDbm = 37;
    const auto transmission = SynthesizeWsprAudio(msg, 1500.0f, 12000.0f);
    REQUIRE(transmission.has_value());

    // WSPR's own transmission starts 1 second into its 120-second slot
    // (hl2/wspr/wspr_rx.hpp's own expectedStartSeconds default) - prepend
    // that much silence so this test's audio lines up with what a real
    // slot buffer looks like, rather than relying on the time search
    // window to paper over an unrealistic t=0 start.
    std::vector<float> slotAudio(12000, 0.0f); // 1.0 s of lead-in silence at 12000 Hz
    slotAudio.insert(slotAudio.end(), transmission->begin(), transmission->end());

    // Slot 0 (epoch 0-119999ms): push the whole buffer early in the slot.
    controller.PushAudio(slotAudio.data(), slotAudio.size(), 1000);
    // Crossing into slot 1 finalizes slot 0's buffer and hands it to the
    // decode thread.
    const float silence = 0.0f;
    controller.PushAudio(&silence, 1, 121000);

    REQUIRE(waiter.WaitFor(30));
    REQUIRE(waiter.result.size() == 1);
    CHECK(waiter.result[0].slotEpochSeconds == 0);
    CHECK(waiter.result[0].message.callsign == "K1JT");
    CHECK(waiter.result[0].message.locator == "FN20");
    CHECK(waiter.result[0].message.powerDbm == 37);
    // toneHz is the middle of the four tones: the synthesised signal's lowest tone is at 1500 Hz, so its middle is 1.5 tone spacings higher.
    CHECK(waiter.result[0].toneHz == Catch::Approx(1500.0 + 1.5 * 12000.0 / 8192.0).margin(1.0));
}

TEST_CASE("WsprRxController discards stale audio instead of splicing when the source switches mid-slot",
          "[wspr][gui]") {
    // Regression test for an audit finding (2026-10-02): MainWindow's
    // "Use RX2" toggle switches which receiver feeds this controller
    // without recreating it, so PushAudioFromSource has to discard an
    // in-progress slot's audio itself when the source changes, rather
    // than appending the new source's audio onto the old source's -
    // which would otherwise shift a real signal's position within the
    // buffer (or splice two unrelated receivers' audio together) and
    // break decoding. This pushes noise tagged source 0, then - still
    // within the SAME slot - the real transmission tagged source 1;
    // decoding correctly proves the noise was discarded rather than
    // prepended before the real signal.
    WsprRxController controller(12000);
    controller.SetFrequencySearchRange(1480.0, 1520.0, 1.0);
    controller.SetTimeSearchWindow(0.2, 0.1);

    DecodeWaiter waiter;
    controller.SetDecodeCallback([&waiter](std::vector<WsprDecode> d) { waiter.OnDecode(std::move(d)); });

    WsprMessage msg;
    msg.callsign = "K9AN";
    msg.locator = "EN50";
    msg.powerDbm = 30;
    const auto transmission = SynthesizeWsprAudio(msg, 1500.0f, 12000.0f);
    REQUIRE(transmission.has_value());
    std::vector<float> slotAudio(12000, 0.0f); // same 1.0 s lead-in as the test above
    slotAudio.insert(slotAudio.end(), transmission->begin(), transmission->end());

    // Source 0 (RX1-equivalent): some noise, early in slot 0.
    std::vector<float> noise(static_cast<size_t>(12000 * 3), 0.1f);
    controller.PushAudioFromSource(noise.data(), noise.size(), /*source=*/0, 1000);
    // Source 1 (RX2-equivalent): the real transmission, still slot 0 -
    // this is the mid-slot switch the fix has to handle.
    controller.PushAudioFromSource(slotAudio.data(), slotAudio.size(), /*source=*/1, 5000);
    // Crossing into slot 1 finalizes slot 0's buffer.
    const float silence = 0.0f;
    controller.PushAudioFromSource(&silence, 1, /*source=*/1, 121000);

    REQUIRE(waiter.WaitFor(30));
    REQUIRE(waiter.result.size() == 1);
    CHECK(waiter.result[0].message.callsign == "K9AN");
    CHECK(waiter.result[0].message.locator == "EN50");
    CHECK(waiter.result[0].message.powerDbm == 30);
}

TEST_CASE("WsprRxController reports nullopt for a slot with no WSPR signal in it", "[wspr][gui]") {
    WsprRxController controller(12000);
    controller.SetFrequencySearchRange(1480.0, 1520.0, 1.0);
    controller.SetTimeSearchWindow(0.2, 0.1);

    DecodeWaiter waiter;
    controller.SetDecodeCallback([&waiter](std::vector<WsprDecode> d) { waiter.OnDecode(std::move(d)); });

    std::vector<float> quiet(static_cast<size_t>(12000 * 115), 0.0f);
    controller.PushAudio(quiet.data(), quiet.size(), 1000);
    const float silence = 0.0f;
    controller.PushAudio(&silence, 1, 121000);

    REQUIRE(waiter.WaitFor(30));
    CHECK(waiter.result.empty());
}

namespace {
std::vector<float> WsprSlotAudio(const char* call, const char* locator, int power, float lowestToneHz, int slowdown, int leadSeconds) {
    WsprMessage msg;
    msg.callsign = call;
    msg.locator = locator;
    msg.powerDbm = power;
    const auto transmission = SynthesizeWsprAudio(msg, lowestToneHz, 12000.0f, slowdown);
    REQUIRE(transmission.has_value());
    std::vector<float> audio(static_cast<size_t>(12000 * leadSeconds), 0.0f);
    audio.insert(audio.end(), transmission->begin(), transmission->end());
    return audio;
}
} // namespace

TEST_CASE("WsprRxController files a slot under the dial frequency it began on", "[wspr][gui]") {
    WsprRxController controller(12000);
    controller.SetFrequencySearchRange(1480.0, 1520.0, 1.0);
    DecodeWaiter waiter;
    controller.SetDecodeCallback([&waiter](std::vector<WsprDecode> d) { waiter.OnDecode(std::move(d)); });

    const auto audio = WsprSlotAudio("K1JT", "FN20", 37, 1500.0f, 1, 1);
    controller.SetDialFrequencyMhz(14.0956);
    controller.PushAudio(audio.data(), audio.size(), 1000);   // slot 0, on 20m
    // Band hopping retunes near the end of the slot, after the transmissions are over: this must not disturb the slot.
    std::vector<float> tail(static_cast<size_t>(12000 * 5), 0.0f);
    controller.PushAudio(tail.data(), tail.size(), 117000);
    controller.SetDialFrequencyMhz(7.0386);
    const float silence = 0.0f;
    controller.PushAudio(&silence, 1, 121000);   // slot 1 begins, on 40m

    REQUIRE(waiter.WaitFor(30));
    REQUIRE(waiter.result.size() == 1);
    CHECK(waiter.result[0].message.callsign == "K1JT");
    CHECK(waiter.result[0].dialMhz == Catch::Approx(14.0956));
    CHECK_FALSE(waiter.result[0].wspr15);
}

TEST_CASE("WsprRxController drops a slot whose dial frequency changed part-way through", "[wspr][gui]") {
    WsprRxController controller(12000);
    controller.SetFrequencySearchRange(1480.0, 1520.0, 1.0);
    DecodeWaiter waiter;
    controller.SetDecodeCallback([&waiter](std::vector<WsprDecode> d) { waiter.OnDecode(std::move(d)); });

    const auto audio = WsprSlotAudio("K1JT", "FN20", 37, 1500.0f, 1, 1);
    controller.SetDialFrequencyMhz(14.0956);
    std::vector<float> first(audio.begin(), audio.begin() + 12000 * 40);
    controller.PushAudio(first.data(), first.size(), 1000);
    controller.SetDialFrequencyMhz(10.1387);   // a manual retune 40 s in: the slot is a mixture of two frequencies
    std::vector<float> rest(audio.begin() + 12000 * 40, audio.end());
    controller.PushAudio(rest.data(), rest.size(), 41000);
    const float silence = 0.0f;
    controller.PushAudio(&silence, 1, 121000);

    CHECK_FALSE(waiter.WaitFor(3));   // nothing is decoded and reported for it
}

TEST_CASE("WsprRxController decodes a WSPR-15 slot", "[wspr][gui][slow]") {
    WsprRxController controller(12000);
    controller.SetWspr15(true);
    DecodeWaiter waiter;
    controller.SetDecodeCallback([&waiter](std::vector<WsprDecode> d) { waiter.OnDecode(std::move(d)); });

    // Lowest tone 1.5 spacings (of 1.4648 / 8 Hz) below the sub-band centre.
    const float lowest = static_cast<float>(1612.5 - 1.5 * kWsprToneSpacingHz / 8.0);
    auto audio = WsprSlotAudio("K9AN", "EN50", 30, lowest, 8, 1);
    std::mt19937 rng(3);
    std::normal_distribution<float> noise(0.0f, 0.05f);
    for (auto& v : audio) v += noise(rng);
    controller.SetDialFrequencyMhz(1.8366);
    // Fifteen-minute slots start on the quarter hour: epoch 0 is one.
    controller.PushAudio(audio.data(), audio.size(), 1000);
    std::vector<float> rest(static_cast<size_t>(12000 * 20), 0.0f);
    controller.PushAudio(rest.data(), rest.size(), 890000);
    const float silence = 0.0f;
    controller.PushAudio(&silence, 1, 901000);

    REQUIRE(waiter.WaitFor(120));
    REQUIRE(waiter.result.size() == 1);
    CHECK(waiter.result[0].slotEpochSeconds == 0);
    CHECK(waiter.result[0].message.callsign == "K9AN");
    CHECK(waiter.result[0].wspr15);
    CHECK(waiter.result[0].toneHz == Catch::Approx(1612.5).margin(0.5));
    CHECK(waiter.result[0].dialMhz == Catch::Approx(1.8366));
}
