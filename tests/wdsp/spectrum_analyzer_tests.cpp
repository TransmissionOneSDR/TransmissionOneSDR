#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>
#include <thread>

#include "hl2/wdsp/spectrum_analyzer.hpp"
#include "hl2/wdsp/wdsp_channel.hpp"

using namespace hl2::wdsp;

namespace {
// Own preloader, 2026-08-03 - same reasoning as wdsp_channel_tests.cpp's
// own g_wisdomPreloader: cross-translation-unit static initialization
// order is UNSPECIFIED in C++, so this file cannot assume that TU's
// preloader has already run before this TU's own tests start.
struct WisdomPreloader {
    WisdomPreloader() { LoadOrCreateWisdom(WDSP_WISDOM_DIR); }
} g_wisdomPreloader;
} // namespace

// RESOLVED 2026-08-03 - these tests used to be tagged "[.]" (Catch2
// hidden/opt-in) and excluded from ctest, after reproducing a genuine
// intermittent native SIGSEGV combining them with the other wdsp tests.
// Root-caused via AddressSanitizer (full story: spectrum_analyzer.cpp's
// own extern "C" block remarks) - a 100%-deterministic heap-buffer-
// overflow READ inside Spectrum() (analyzer.c:1651), caused by this
// wrapper wrongly assuming dINREAL was `float`. comm.h itself
// unconditionally `#define`s `_Thetis` ("manage differences among
// consoles" - WDSP's own upstream default), which makes dINREAL resolve
// to `double`. Fixed by having SpectrumAnalyzer::Feed convert to double
// before calling the native Spectrum(). Confirmed fixed: 30/30 clean runs
// combining these tests with wdsp_channel_tests.cpp/
// wdsp_tx_channel_tests.cpp (previously crashed roughly 1-in-4 to
// 1-in-2 runs) - un-hidden and re-enabled in ctest's own discovery
// (tests/CMakeLists.txt no longer excludes [spectrum]).
//
// (fftw_make_planner_thread_safe() in wdsp_channel.cpp's LoadOrCreateWisdom
// was an earlier, incorrect theory tried before this was root-caused -
// left in place, still harmless/correct practice, just not what actually
// fixed this.)

TEST_CASE("SpectrumAnalyzer opens and closes without crashing", "[wdsp][spectrum]") {
    SpectrumAnalyzer analyzer(/*disp=*/0, /*sampleRate=*/48000, /*bufferSize=*/1024);
    REQUIRE(analyzer.PixelCount() == 800);
    // Destructor runs at scope exit - a crash there would fail the test.
}

TEST_CASE("SpectrumAnalyzer::Feed rejects a mismatched buffer size", "[wdsp][spectrum]") {
    SpectrumAnalyzer analyzer(/*disp=*/1, /*sampleRate=*/48000, /*bufferSize=*/1024);

    std::vector<float> wrongSize(512, 0.0f);
    REQUIRE_THROWS_AS(analyzer.Feed(wrongSize, wrongSize), std::invalid_argument);
}

TEST_CASE("SpectrumAnalyzer::Feed accepts silence without crashing", "[wdsp][spectrum]") {
    SpectrumAnalyzer analyzer(/*disp=*/2, /*sampleRate=*/48000, /*bufferSize=*/1024);
    std::vector<float> silence(1024, 0.0f);
    for (int i = 0; i < 10; i++) analyzer.Feed(silence, silence);
}

TEST_CASE("SpectrumAnalyzer eventually produces a pixel frame from real audio", "[wdsp][spectrum]") {
    SpectrumAnalyzer analyzer(/*disp=*/3, /*sampleRate=*/48000, /*bufferSize=*/1024, /*fftSize=*/4096, /*frameRate=*/15, /*pixelCount=*/400);

    std::vector<float> i(1024), q(1024);
    for (size_t n = 0; n < i.size(); n++) {
        float phase = static_cast<float>(n) * 0.05f;
        i[n] = 0.5f * std::sin(phase);
        q[n] = 0.5f * std::cos(phase);
    }

    // WDSP's own analyzer computes FFT frames asynchronously (a native
    // worker thread, see analyzer.c's sendbuf/dispatcher) - feed at the
    // real pace this data represents (1024 samples @ 48kHz = ~21.3ms per
    // buffer), matching how the real app's RX callback actually delivers
    // audio.
    std::vector<float> pixels;
    bool gotFrame = false;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < deadline) {
        analyzer.Feed(i, q);
        if (analyzer.GetPixels(pixels)) {
            gotFrame = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::microseconds(21333));
    }

    REQUIRE(gotFrame);
    REQUIRE(pixels.size() == 400);
}

TEST_CASE("SpectrumAnalyzer::SetZoomPan doesn't crash across its full range", "[wdsp][spectrum]") {
    SpectrumAnalyzer analyzer(/*disp=*/4, /*sampleRate=*/48000, /*bufferSize=*/1024);
    std::vector<float> silence(1024, 0.0f);

    // Full span (no zoom) through maximum zoom, panned to both edges and
    // the middle - re-invokes SetAnalyzer each call (see SetZoomPan's own
    // remarks), so this also exercises that re-configuration path
    // repeatedly without crashing.
    for (double zoom : {0.0, 0.25, 0.5, 0.75, 1.0}) {
        for (double pan : {0.0, 0.5, 1.0}) {
            analyzer.SetZoomPan(zoom, pan);
            analyzer.Feed(silence, silence);
        }
    }
}

TEST_CASE("SpectrumAnalyzer::GetVisibleOffsetRangeHz is symmetric at full span", "[wdsp][spectrum]") {
    // No SetZoomPan call at all - constructor defaults (zoom=0.0, pan=0.5)
    // should already give the full, centered span.
    SpectrumAnalyzer analyzer(/*disp=*/5, /*sampleRate=*/48000, /*bufferSize=*/1024);
    auto [lo, hi] = analyzer.GetVisibleOffsetRangeHz(48000.0);
    REQUIRE(lo < 0.0);
    REQUIRE(hi > 0.0);
    REQUIRE(lo == Catch::Approx(-hi).epsilon(0.001));
}

TEST_CASE("SpectrumAnalyzer::GetVisibleOffsetRangeHz narrows as zoom increases", "[wdsp][spectrum]") {
    SpectrumAnalyzer analyzer(/*disp=*/6, /*sampleRate=*/48000, /*bufferSize=*/1024);
    auto [lo0, hi0] = analyzer.GetVisibleOffsetRangeHz(48000.0);
    analyzer.SetZoomPan(/*zoom=*/0.8, /*pan=*/0.5);
    auto [lo1, hi1] = analyzer.GetVisibleOffsetRangeHz(48000.0);
    REQUIRE((hi1 - lo1) < (hi0 - lo0));
    // Still centered at pan=0.5.
    REQUIRE(lo1 == Catch::Approx(-hi1).epsilon(0.01));
}

TEST_CASE("SpectrumAnalyzer::GetVisibleOffsetRangeHz shifts toward the low edge as pan decreases", "[wdsp][spectrum]") {
    SpectrumAnalyzer analyzer(/*disp=*/7, /*sampleRate=*/48000, /*bufferSize=*/1024);
    analyzer.SetZoomPan(/*zoom=*/0.8, /*pan=*/0.0);
    auto [lo, hi] = analyzer.GetVisibleOffsetRangeHz(48000.0);
    // Panned fully to the low edge of the (still full, zoom<1) span -
    // the visible window's own low edge should sit at/near the analyzer's
    // own minimum possible offset, well below the center (unlike pan=0.5's
    // symmetric case above).
    REQUIRE(hi < 0.0); // whole visible window is below center
    REQUIRE(lo < hi);
}
