#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <thread>

#include "camera_capture.hpp"

using hl2::gui::CameraCapture;

TEST_CASE("Camera: listing devices works with or without a camera attached", "[gui][camera]") {
    const auto devices = CameraCapture::ListDevices();   // empty on a PC with no camera - must not crash or hang
    for (const auto& device : devices) {
        CHECK_FALSE(device.name.isEmpty());
        CHECK_FALSE(device.symbolicLink.isEmpty());
    }
}

TEST_CASE("Camera: an unknown device reports failure and never produces a frame", "[gui][camera]") {
    CameraCapture capture("\\?\this-camera-does-not-exist");
    for (int i = 0; i < 60 && !capture.Failed(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(capture.Failed());
    CHECK(capture.Frame().isNull());
    CHECK(capture.Sequence() == 0);
}
