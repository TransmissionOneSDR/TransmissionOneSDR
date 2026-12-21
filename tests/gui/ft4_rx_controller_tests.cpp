#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <condition_variable>
#include <mutex>

#include "ft4_rx_controller.hpp"
#include "hl2/ft8/ft8_qso.hpp"

using namespace hl2::gui;
using namespace hl2::ft8;

namespace {
struct DecodeWaiter {
    std::mutex mutex;
    std::condition_variable cv;
    bool got = false;
    std::optional<Ft4Decode> result;

    void OnDecode(std::vector<Ft4Decode> decodes) {
        std::lock_guard lock(mutex);
        got = true;
        result = decodes.empty() ? std::nullopt : std::optional<Ft4Decode>(decodes.front());
        cv.notify_one();
    }

    bool WaitFor(int seconds) {
        std::unique_lock lock(mutex);
        return cv.wait_for(lock, std::chrono::seconds(seconds), [this] { return got; });
    }
};
} // namespace

TEST_CASE("Ft4RxController decodes a full 7.5s slot's worth of pushed audio and reports it via the callback", "[ft4][gui]") {
    Ft4RxController controller(12000);
    controller.SetFrequencySearchRange(1500.0, 1800.0, 3.125);
    controller.SetTimeSearchWindow(0.5, 0.01);

    DecodeWaiter waiter;
    controller.SetDecodeCallback([&waiter](std::vector<Ft4Decode> d) { waiter.OnDecode(std::move(d)); });

    StandardMessageFields fields;
    fields.call1 = "CQ";
    fields.call2 = "K1JT";
    fields.gridOrReport = "FN20";
    const auto audio = SynthesizeFt4MessageAudio(fields, 1650.0f, 12000.0f);
    REQUIRE(audio.has_value());

    // Slot boundaries are at multiples of 7500ms - 500ms into slot 0, then
    // crossing into slot 1 at 7500+500=8000ms to finalize it.
    controller.PushAudio(audio->data(), audio->size(), 500);
    const float silence = 0.0f;
    controller.PushAudio(&silence, 1, 8000);

    REQUIRE(waiter.WaitFor(10));
    REQUIRE(waiter.result.has_value());
    CHECK(waiter.result->slotEpochMillis == 0);
    CHECK(waiter.result->fields.call1 == "CQ");
    CHECK(waiter.result->fields.call2 == "K1JT");
    CHECK(waiter.result->fields.gridOrReport == "FN20");
    CHECK(waiter.result->toneHz == Catch::Approx(1650.0).margin(5.0));
}

TEST_CASE("Ft4RxController reports nullopt for a slot with no FT4 signal in it", "[ft4][gui]") {
    Ft4RxController controller(12000);
    controller.SetFrequencySearchRange(1500.0, 1800.0, 3.125);
    controller.SetTimeSearchWindow(0.5, 0.01);

    DecodeWaiter waiter;
    controller.SetDecodeCallback([&waiter](std::vector<Ft4Decode> d) { waiter.OnDecode(std::move(d)); });

    std::vector<float> quiet(static_cast<size_t>(12000 * 7.0), 0.0f);
    controller.PushAudio(quiet.data(), quiet.size(), 15000);
    const float silence = 0.0f;
    controller.PushAudio(&silence, 1, 22500);

    REQUIRE(waiter.WaitFor(10));
    CHECK(!waiter.result.has_value());
}
