#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <thread>

#include "hl2/helper/receivers.hpp"

namespace {
void WaitFor(const std::atomic<std::size_t>& value) {
    for (int n = 0; n < 500 && value.load() == 0; ++n) std::this_thread::sleep_for(std::chrono::milliseconds(10));
}
const wchar_t* const kMissing = L"C:\\no-such-folder\\helper.exe";
}

TEST_CASE("RTL-SDR and RX-888 support that is not installed is reported", "[helper]") {
    std::string error;
    hl2::helper::RtlSdrReceiver rtl({}, {}, kMissing);
    CHECK_FALSE(rtl.Open(&error));
    CHECK(error.find("RTL-SDR support is not installed") != std::string::npos);
    hl2::helper::Rx888Receiver rx({}, kMissing);
    CHECK_FALSE(rx.Open(&error));
    CHECK(error.find("RX-888 support is not installed") != std::string::npos);
}

TEST_CASE("Two RX-888 receivers come through the helper program, each with its own frequency", "[helper]") {
    hl2::helper::Rx888Receiver receiver({}, std::filesystem::path(HL2_FAKE_USB_HELPER).wstring());
    std::string error;
    REQUIRE(receiver.Open(&error));
    CHECK(receiver.FirmwareMajor() == 3);
    receiver.SetFrequencyHz(0, 7.0e6);
    receiver.SetFrequencyHz(1, 14.0e6);
    std::atomic<std::size_t> got{0};
    std::atomic<bool> right{true};
    REQUIRE(receiver.Start(2, [&](const hl2::rx888::Pipeline::Batch& batch) {
        right = batch.size() == 2 && batch[0].size() == 256 && batch[1].size() == 256 && batch[0][0].i == 0.5f && batch[1][0].i == 1.5f &&
                batch[0][0].q == 7.0f && batch[1][0].q == 14.0f;
        got += batch[0].size();
    }, &error));
    WaitFor(got);
    receiver.Stop();
    const std::size_t atStop = got.load();
    CHECK(atStop > 0);
    CHECK(right.load());
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(got.load() == atStop);
}

TEST_CASE("RTL-SDR samples come through the helper program", "[helper]") {
    hl2::helper::RtlSdrReceiver receiver({}, {}, std::filesystem::path(HL2_FAKE_USB_HELPER).wstring());
    std::string error;
    REQUIRE(receiver.Open(&error));
    receiver.SetFrequencyHz(14074000);
    std::atomic<std::size_t> got{0};
    REQUIRE(receiver.Start([&](const std::vector<hl2::protocol2::IqSampleF>& s) { got += s.size(); }, &error));
    WaitFor(got);
    receiver.Stop();
    CHECK(got.load() >= 256);
}
