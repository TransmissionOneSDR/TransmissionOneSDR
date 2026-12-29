#include "render_benchmark.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace hl2::gui;

namespace {
RenderMeasurement Measured(double spectrumMs, double waterfallMs) {
    RenderMeasurement m;
    m.valid = true;
    m.spectrumMs = spectrumMs;
    m.waterfallMs = waterfallMs;
    m.spectrumWidthPx = 1600;
    m.spectrumHeightPx = 420;
    return m;
}
} // namespace

TEST_CASE("optimizer: frame rates snap down to the steps the box offers", "[gui][optimizer]") {
    CHECK(SnapFpsDown(14.0) == 15);
    CHECK(SnapFpsDown(29.9) == 24);
    CHECK(SnapFpsDown(30.0) == 30);
    CHECK(SnapFpsDown(59.0) == 45);
    CHECK(SnapFpsDown(500.0) == 144);
}

TEST_CASE("optimizer: a slow shared-graphics laptop gets a low frame rate, the CPU renderer and light 3D", "[gui][optimizer]") {
    HardwareProfile hw;
    hw.logicalCores = 4;
    hw.ramGb = 8.0;
    hw.integratedGpu = true;
    hw.screenRefreshHz = 60.0;
    const RenderRecommendation r = RecommendRender(hw, Measured(12.0, 1.5), 2);
    CHECK_FALSE(r.gpuSpectrum);
    CHECK(r.spectrumFps <= 20);
    CHECK(r.quality3d == 0);
    CHECK(r.historyRows3d == 64);
    CHECK_FALSE(r.enable3d);
    // The chosen rate keeps the interface thread inside its half share (plus rounding to a step).
    CHECK(r.estimatedLoadPercent <= 60.0);
}

TEST_CASE("optimizer: a fast CPU on integrated graphics gets a higher rate than a slow one", "[gui][optimizer]") {
    HardwareProfile hw;
    hw.logicalCores = 8;
    hw.ramGb = 16.0;
    hw.integratedGpu = true;
    const RenderRecommendation slow = RecommendRender(hw, Measured(10.0, 1.0), 2);
    const RenderRecommendation fast = RecommendRender(hw, Measured(3.0, 0.4), 2);
    CHECK_FALSE(fast.gpuSpectrum);
    CHECK(fast.spectrumFps > slow.spectrumFps);
    CHECK(fast.spectrumFps <= 60);   // integrated graphics never go past 60
}

TEST_CASE("optimizer: a strong PC with a real graphics card uses the GPU, a high rate and high 3D quality", "[gui][optimizer]") {
    HardwareProfile hw;
    hw.logicalCores = 16;
    hw.ramGb = 32.0;
    hw.integratedGpu = false;
    hw.gpuUsable = true;
    hw.screenRefreshHz = 144.0;
    const RenderRecommendation r = RecommendRender(hw, Measured(5.0, 0.6), 2);
    CHECK(r.gpuSpectrum);
    CHECK(r.spectrumFps >= 90);
    CHECK(r.spectrumFps <= 120);
    CHECK(r.quality3d == 2);
    CHECK(r.historyRows3d == 256);
    CHECK(r.enable3d);
}

TEST_CASE("optimizer: the frame rate never goes above what the screen shows", "[gui][optimizer]") {
    HardwareProfile hw;
    hw.logicalCores = 16;
    hw.ramGb = 32.0;
    hw.screenRefreshHz = 60.0;
    const RenderRecommendation r = RecommendRender(hw, Measured(1.0, 0.2), 2);
    CHECK(r.spectrumFps <= 60);
}

TEST_CASE("optimizer: a dedicated card whose driver cannot draw the GPU spectrum keeps the CPU renderer", "[gui][optimizer]") {
    HardwareProfile hw;
    hw.integratedGpu = false;
    hw.gpuUsable = false;
    const RenderRecommendation r = RecommendRender(hw, Measured(4.0, 0.5), 2);
    CHECK_FALSE(r.gpuSpectrum);
}

TEST_CASE("optimizer: with nothing measured the old fixed presets are used", "[gui][optimizer]") {
    HardwareProfile hw;
    hw.integratedGpu = true;
    CHECK(RecommendRender(hw, RenderMeasurement{}, 2).spectrumFps == 30);
    hw.integratedGpu = false;
    CHECK(RecommendRender(hw, RenderMeasurement{}, 2).spectrumFps == 60);
}

TEST_CASE("optimizer: more receivers cost more frame time and lower the rate", "[gui][optimizer]") {
    HardwareProfile hw;
    hw.logicalCores = 6;
    hw.ramGb = 16.0;
    hw.integratedGpu = true;
    const RenderMeasurement m = Measured(6.0, 0.8);
    CHECK(RecommendRender(hw, m, 1).spectrumFps >= RecommendRender(hw, m, 2).spectrumFps);
}
