#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <condition_variable>
#include <mutex>

#include "ft8_rx_controller.hpp"
#include "hl2/ft8/ft8_crc.hpp"
#include "hl2/ft8/ft8_ldpc.hpp"
#include "hl2/ft8/ft8_message.hpp"
#include "hl2/ft8/ft8_modulator.hpp"
#include "hl2/ft8/ft8_symbols.hpp"
#include "web_decode.hpp"

using namespace hl2::gui;
using namespace hl2::ft8;

namespace {
std::vector<float> BuildTransmission(const StandardMessageFields& fields, float baseFreqHz, float sampleRateHz) {
    const auto packed = PackStandardMessage(fields);
    REQUIRE(packed.has_value());
    const auto codeword = EncodeLdpc174(AppendCrc14(*packed));
    const auto txSymbols = BuildTransmittedSymbols(CodewordToSymbols(codeword));
    return GenerateFt8Audio(txSymbols, baseFreqHz, sampleRateHz);
}

// A tiny rendezvous so the test can block (with a timeout) for the
// decode callback, which fires on Ft8RxController's own background
// thread.
struct DecodeWaiter {
    std::mutex mutex;
    std::condition_variable cv;
    bool got = false;
    std::optional<Ft8Decode> result;

    void OnDecode(std::vector<Ft8Decode> decodes) {
        std::lock_guard lock(mutex);
        got = true;
        result = decodes.empty() ? std::nullopt : std::optional<Ft8Decode>(decodes.front());
        cv.notify_one();
    }

    bool WaitFor(int seconds) {
        std::unique_lock lock(mutex);
        return cv.wait_for(lock, std::chrono::seconds(seconds), [this] { return got; });
    }
};
} // namespace

TEST_CASE("Ft8RxController decodes a full slot's worth of pushed audio and reports it via the callback", "[ft8][gui]") {
    Ft8RxController controller(12000);
    controller.SetFrequencySearchRange(1500.0, 1800.0, 3.125);
    controller.SetTimeSearchWindow(0.5, 0.02);

    DecodeWaiter waiter;
    controller.SetDecodeCallback([&waiter](std::vector<Ft8Decode> d) { waiter.OnDecode(std::move(d)); });

    StandardMessageFields fields;
    fields.call1 = "CQ";
    fields.call2 = "K1JT";
    fields.gridOrReport = "FN20";
    const auto audio = BuildTransmission(fields, 1650.0f, 12000.0f);

    // Slot 0 (epoch 0-14999ms): the whole clean transmission, pushed as
    // one chunk starting right at the slot's own t=0 - a real audio
    // callback would push many small chunks instead, but PushAudio's
    // slot bookkeeping only cares about the wall-clock time of each call,
    // not how the audio within a slot is chunked.
    controller.PushAudio(audio.data(), audio.size(), 500);
    // Crossing into slot 1 finalizes slot 0's buffer and hands it to the
    // decode thread.
    const float silence = 0.0f;
    controller.PushAudio(&silence, 1, 15500);

    REQUIRE(waiter.WaitFor(10));
    REQUIRE(waiter.result.has_value());
    CHECK(waiter.result->slotEpochSeconds == 0);
    CHECK(waiter.result->fields.call1 == "CQ");
    CHECK(waiter.result->fields.call2 == "K1JT");
    CHECK(waiter.result->fields.gridOrReport == "FN20");
    // toneHz (2026-10-02, spectrum decode-marker feature) - the sync
    // search's own frequency resolution (freqStepHz=3.125 here) means
    // this won't land exactly on 1650.0, just close to it.
    CHECK(waiter.result->toneHz == Catch::Approx(1650.0).margin(5.0));
}

TEST_CASE("Ft8RxController reports nullopt for a slot with no FT8 signal in it", "[ft8][gui]") {
    Ft8RxController controller(12000);
    controller.SetFrequencySearchRange(1500.0, 1800.0, 3.125);
    controller.SetTimeSearchWindow(0.5, 0.02);

    DecodeWaiter waiter;
    controller.SetDecodeCallback([&waiter](std::vector<Ft8Decode> d) { waiter.OnDecode(std::move(d)); });

    std::vector<float> quiet(static_cast<size_t>(12000 * 14.5), 0.0f);
    controller.PushAudio(quiet.data(), quiet.size(), 30000);
    const float silence = 0.0f;
    controller.PushAudio(&silence, 1, 45500);

    REQUIRE(waiter.WaitFor(10));
    CHECK(!waiter.result.has_value());
}

TEST_CASE("Ft8RxController decodes early, then adds only what the complete slot has that is new", "[ft8][gui]") {
    Ft8RxController controller(12000);
    controller.SetFrequencySearchRange(1500.0, 1800.0, 3.125);
    controller.SetTimeSearchWindow(0.5, 0.02);

    std::mutex mutex;
    std::condition_variable cv;
    std::vector<std::vector<Ft8Decode>> passes;
    std::vector<int64_t> done;
    controller.SetDecodeCallback([&](std::vector<Ft8Decode> d) {
        std::lock_guard lock(mutex);
        passes.push_back(std::move(d));
    });
    controller.SetPassDoneCallback([&](int64_t slot) {
        std::lock_guard lock(mutex);
        done.push_back(slot);
        cv.notify_one();
    });
    const auto waitForPasses = [&](size_t count) {
        std::unique_lock lock(mutex);
        return cv.wait_for(lock, std::chrono::seconds(30), [&] { return done.size() >= count; });
    };

    StandardMessageFields fields;
    fields.call1 = "CQ";
    fields.call2 = "K1JT";
    fields.gridOrReport = "FN20";
    auto audio = BuildTransmission(fields, 1650.0f, 12000.0f);
    audio.resize(static_cast<size_t>(12000 * 13.6), 0.0f);

    const float silence = 0.0f;
    controller.PushAudio(&silence, 0, 15000);                       // the start of slot 15
    controller.PushAudio(audio.data(), audio.size(), 15000 + 13600); // past the early point, the slot not yet over
    REQUIRE(waitForPasses(1));
    {
        std::lock_guard lock(mutex);
        REQUIRE(passes[0].size() == 1);
        CHECK(passes[0][0].fields.call2 == "K1JT");
        CHECK(done[0] == 15);
    }
    controller.PushAudio(&silence, 1, 30100);                        // the next slot: slot 15 is complete
    REQUIRE(waitForPasses(2));
    std::lock_guard lock(mutex);
    CHECK(passes[1].empty());                                        // the same station is not reported twice
    CHECK(done[1] == 15);
}

// A WebSDR's sound arrives late. It is fed as that window feeds it: small blocks, stamped kWebDecodeDelayMillis before they arrive.
TEST_CASE("Ft8RxController decodes sound that arrives late from a WebSDR", "[ft8][gui][webdecode]") {
    StandardMessageFields fields;
    fields.call1 = "CQ";
    fields.call2 = "K1JT";
    fields.gridOrReport = "FN20";
    const auto signal = BuildTransmission(fields, 1650.0f, 12000.0f);

    for (const int delayMillis : {50, 1200, 2500}) {
        Ft8RxController controller(12000);
        controller.SetFrequencySearchRange(1500.0, 1800.0, 3.125);
        controller.SetTimeSearchWindow(kWebDecodeTimeWindowSeconds, 0.02);
        DecodeWaiter waiter;
        controller.SetDecodeCallback([&waiter](std::vector<Ft8Decode> d) {
            if (!d.empty()) waiter.OnDecode(std::move(d));
        });

        // 40 s of sound at the sender's end, with the transmission starting half a second into the slot that begins at 15 s.
        std::vector<float> air(12000 * 40, 0.0f);
        std::copy(signal.begin(), signal.end(), air.begin() + 12000 * 31 / 2);
        for (size_t at = 0; at + 1200 <= air.size(); at += 1200) {
            const int64_t sent = static_cast<int64_t>(at / 12);
            controller.PushAudio(air.data() + at, 1200, sent + delayMillis - kWebDecodeDelayMillis);
        }
        INFO("delay " << delayMillis << " ms");
        REQUIRE(waiter.WaitFor(20));
        CHECK(waiter.result->slotEpochSeconds == 15);
        CHECK(waiter.result->fields.call2 == "K1JT");
    }
}

TEST_CASE("A WebSDR decode mode is given the band's usual frequency", "[webdecode]") {
    CHECK(WebDecodeDialMhz(WebDecodeMode::Ft8, 14.200) == 14.074);
    CHECK(WebDecodeDialMhz(WebDecodeMode::Ft4, 7.150) == 7.0475);
    CHECK(WebDecodeDialMhz(WebDecodeMode::Wspr, 10.120) == 10.1387);
    CHECK(WebDecodeDialMhz(WebDecodeMode::Ft8, 0.909) == 0.0);
    CHECK(WebDecodeDialMhz(WebDecodeMode::Off, 14.200) == 0.0);
    CHECK(WebDecodeSlotIsCurrent(30000, 30500));
    CHECK_FALSE(WebDecodeSlotIsCurrent(15000, 30500));
}

// Changing decode mode in WebSDRs once froze the window while a backlog of decodes was worked through (2026-12-29).
TEST_CASE("Ft8RxController drops slots still waiting when it is closed", "[ft8][gui]") {
    const std::vector<float> noise(12000 * 14, 0.01f);
    const float silence = 0.0f;
    const auto start = std::chrono::steady_clock::now();
    {
        Ft8RxController controller(12000);
        for (int slot = 0; slot < 20; ++slot) controller.PushAudio(noise.data(), noise.size(), slot * 15000 + 500);
        controller.PushAudio(&silence, 1, 20 * 15000 + 500);
    }
    // At most the one decode already running; twenty of them would take far longer.
    CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(30));
}

TEST_CASE("Ft8RxController only listening makes no early pass", "[ft8][gui]") {
    StandardMessageFields fields;
    fields.call1 = "CQ";
    fields.call2 = "K1JT";
    fields.gridOrReport = "FN20";
    const auto audio = BuildTransmission(fields, 1650.0f, 12000.0f);

    Ft8RxController controller(12000);
    controller.SetListenOnly();
    controller.SetFrequencySearchRange(1500.0, 1800.0, 3.125);
    controller.SetTimeSearchWindow(0.5, 0.02);
    DecodeWaiter waiter;
    controller.SetDecodeCallback([&waiter](std::vector<Ft8Decode> d) { waiter.OnDecode(std::move(d)); });

    // Past the time of the early pass, with the slot still open.
    const float silence = 0.0f;
    controller.PushAudio(audio.data(), audio.size(), 500);
    controller.PushAudio(&silence, 1, 13800);
    CHECK_FALSE(waiter.WaitFor(3));

    controller.PushAudio(&silence, 1, 15500);
    REQUIRE(waiter.WaitFor(20));
    CHECK(waiter.result.has_value());
}
