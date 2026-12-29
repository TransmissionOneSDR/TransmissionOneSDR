#include <cmath>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <vector>

#include "waterfall_3d_render_utils.hpp"

using namespace hl2::gui;

TEST_CASE("ResolveMeshDimensions returns strictly increasing density per quality tier", "[gui][waterfall3d]") {
    auto low = ResolveMeshDimensions(Waterfall3DQuality::Low);
    auto medium = ResolveMeshDimensions(Waterfall3DQuality::Medium);
    auto high = ResolveMeshDimensions(Waterfall3DQuality::High);
    auto ultra = ResolveMeshDimensions(Waterfall3DQuality::Ultra);

    REQUIRE(low.cols < medium.cols);
    REQUIRE(medium.cols < high.cols);
    REQUIRE(high.cols < ultra.cols);
    REQUIRE(low.rows < medium.rows);
    REQUIRE(medium.rows < high.rows);
    REQUIRE(high.rows < ultra.rows);

    // Medium must stay exactly the feature's original 2026-08-24 grid
    // (128x96) - an existing session's "feels about right" default
    // shouldn't silently change out from under it.
    REQUIRE(medium.cols == 128);
    REQUIRE(medium.rows == 96);
}

TEST_CASE("Waterfall3DQualityFromInt round-trips the four combo rows", "[gui][waterfall3d]") {
    REQUIRE(Waterfall3DQualityFromInt(0) == Waterfall3DQuality::Low);
    REQUIRE(Waterfall3DQualityFromInt(1) == Waterfall3DQuality::Medium);
    REQUIRE(Waterfall3DQualityFromInt(2) == Waterfall3DQuality::High);
    REQUIRE(Waterfall3DQualityFromInt(3) == Waterfall3DQuality::Ultra);
    // Out-of-range falls back to Medium rather than reading garbage/crashing.
    REQUIRE(Waterfall3DQualityFromInt(99) == Waterfall3DQuality::Medium);
    REQUIRE(Waterfall3DQualityFromInt(-1) == Waterfall3DQuality::Medium);
}

TEST_CASE("Saved styles that no longer exist read as Holographic", "[gui][waterfall3d]") {
    for (const int gone : {-1, 0, 1, 2, 3, 7, 42}) REQUIRE(Waterfall3DMeshStyleFromInt(gone) == Waterfall3DMeshStyle::Holographic);
}

TEST_CASE("Camera presets map from the combo rows", "[gui][waterfall3d]") {
    REQUIRE(Waterfall3DCameraFromInt(0) == Waterfall3DCamera::Angled);
    REQUIRE(Waterfall3DCameraFromInt(1) == Waterfall3DCamera::Raised);
    REQUIRE(Waterfall3DCameraFromInt(2) == Waterfall3DCamera::Overhead);
    REQUIRE(Waterfall3DCameraFromInt(99) == Waterfall3DCamera::Angled);
    // The overhead view looks (almost) straight down and keeps a usable up vector.
    const auto top = Waterfall3DCameraViewFor(Waterfall3DCamera::Overhead);
    REQUIRE(top.eye[1] > 2.0f);
    REQUIRE(top.target[1] == 0.0f);
}

TEST_CASE("Waterfall3DBuiltinGradientNames lists exactly the terrain presets", "[gui][waterfall3d]") {
    auto names = Waterfall3DBuiltinGradientNames();
    REQUIRE(names.size() == 7);
    REQUIRE(names.contains("Holo Violet"));
    REQUIRE(names.contains("Classic Terrain"));
    REQUIRE(names.contains("Thermal"));
    REQUIRE(names.contains("Ocean Depth"));
    REQUIRE(names.contains("Arctic Mono"));
}

TEST_CASE("Waterfall3DBuiltinGradientStops returns sorted, full-range stops for every named preset", "[gui][waterfall3d]") {
    for (const auto& name : Waterfall3DBuiltinGradientNames()) {
        auto stops = Waterfall3DBuiltinGradientStops(name);
        REQUIRE(stops.size() >= 2);
        REQUIRE(stops.front().offset == 0.0);
        REQUIRE(stops.back().offset == 1.0);
        for (size_t i = 0; i + 1 < stops.size(); ++i) {
            REQUIRE(stops[i].offset <= stops[i + 1].offset);
        }
    }
}

TEST_CASE("Waterfall3DBuiltinGradientStops falls back to Classic Terrain for an unknown name", "[gui][waterfall3d]") {
    auto unknown = Waterfall3DBuiltinGradientStops("Some Deleted Custom Gradient Name");
    auto classic = Waterfall3DBuiltinGradientStops("Classic Terrain");
    REQUIRE(unknown.size() == classic.size());
    for (size_t i = 0; i < unknown.size(); ++i) {
        REQUIRE(unknown[i].offset == classic[i].offset);
        REQUIRE(unknown[i].r == classic[i].r);
    }
}

TEST_CASE("SmoothRowValues with radius 0 returns the input unchanged", "[gui][waterfall3d]") {
    std::vector<float> values = {-140.0f, -90.0f, -80.0f, -130.0f};
    auto out = SmoothRowValues(values, 0);
    REQUIRE(out == values);
}

TEST_CASE("SmoothRowValues flattens an isolated spike toward its neighbors", "[gui][waterfall3d]") {
    std::vector<float> values = {-130.0f, -130.0f, -60.0f, -130.0f, -130.0f};
    auto out = SmoothRowValues(values, 1);
    REQUIRE(out.size() == values.size());
    // The spike itself should be pulled down (averaged with its two quiet
    // neighbors), and it should still be the loudest point in the row.
    REQUIRE(out[2] < values[2]);
    REQUIRE(out[2] > values[0]);
    REQUIRE(out[2] == out[2]); // not NaN
    float maxOut = *std::max_element(out.begin(), out.end());
    REQUIRE(maxOut == out[2]);
}

TEST_CASE("SmoothRowValues leaves a flat row flat", "[gui][waterfall3d]") {
    std::vector<float> values(8, -100.0f);
    auto out = SmoothRowValues(values, 2);
    for (float v : out) REQUIRE(v == -100.0f);
}

TEST_CASE("SmoothRowValues edge-clamps rather than wrapping around the row", "[gui][waterfall3d]") {
    // A loud value at the very first column should NOT bleed into the
    // averaging window as if the row were circular - only its real
    // in-bounds neighbors should count.
    std::vector<float> values = {-60.0f, -130.0f, -130.0f, -130.0f, -60.0f};
    auto out = SmoothRowValues(values, 1);
    // First element averages with only itself + index 1 (2 samples), not
    // wrapping to the last element.
    REQUIRE(out[0] == Catch::Approx((-60.0f + -130.0f) / 2.0f));
    REQUIRE(out[4] == Catch::Approx((-130.0f + -60.0f) / 2.0f));
}

TEST_CASE("SmoothRowValues no-ops on a too-short row rather than crashing", "[gui][waterfall3d]") {
    std::vector<float> single = {-90.0f};
    REQUIRE(SmoothRowValues(single, 1) == single);
    std::vector<float> empty;
    REQUIRE(SmoothRowValues(empty, 1).empty());
}

TEST_CASE("ResampleRowPeak keeps a narrow peak when a 3840-value row is fitted to 512 columns", "[gui][waterfall3d]") {
    std::vector<float> row(3840, -100.0f);
    row[1234] = -20.0f;
    auto out = ResampleRowPeak(row, 512);
    REQUIRE(out.size() == 512);
    REQUIRE(*std::max_element(out.begin(), out.end()) == Catch::Approx(-20.0f));
    REQUIRE(std::count_if(out.begin(), out.end(), [](float v) { return v > -50.0f; }) == 1);
}

TEST_CASE("ResampleRowPeak repeats the nearest value for a row shorter than the column count", "[gui][waterfall3d]") {
    auto out = ResampleRowPeak({1.0f, 2.0f}, 4);
    REQUIRE(out == std::vector<float>{1.0f, 1.0f, 2.0f, 2.0f});
}

TEST_CASE("ResampleRowPeak of an empty row is all zero", "[gui][waterfall3d]") {
    auto out = ResampleRowPeak({}, 3);
    REQUIRE(out == std::vector<float>{0.0f, 0.0f, 0.0f});
}

TEST_CASE("The holographic style maps from its combo row and builds whole lines", "[gui][waterfall3d]") {
    REQUIRE(Waterfall3DMeshStyleFromInt(4) == Waterfall3DMeshStyle::Holographic);
    REQUIRE(Waterfall3DShaderMode(Waterfall3DMeshStyle::Holographic) == 3);

    const auto small = HologramVertices(4, 2);
    const auto wider = HologramVertices(5, 2);
    REQUIRE(small.size() % 2 == 0);
    REQUIRE(wider.size() - small.size() == 2 * 2);   // one more column: one more streak in each row

    // The streaks come last, farthest row first, each a foot and a tip at the same place.
    const size_t first = small.size() - 4 * 2 * 2;
    REQUIRE(small[first].u == 0.0f);
    REQUIRE(small[first].v == 1.0f);       // foot, depth 1
    REQUIRE(small[first + 1].u == 0.0f);
    REQUIRE(small[first + 1].v == 3.0f);   // tip, depth 1
    REQUIRE(small.back().u == 1.0f);
    REQUIRE(small.back().v == 2.0f);       // tip, depth 0

    REQUIRE(HologramVertices(1, 2).empty());
    // No grid line runs across the view: every grid line stays on one wall.
    for (size_t i = 0; i < first; i += 2)
        REQUIRE((small[i].u < 0.5f) == (small[i + 1].u < 0.5f));
    // The side walls are the first kHologramGridVertices vertices (grid kinds have v >= 4), so the widgets can leave them out by starting later.
    REQUIRE(small.size() > static_cast<size_t>(kHologramGridVertices));
    for (size_t i = 0; i < small.size(); ++i) REQUIRE((small[i].v >= 4.0f) == (i < static_cast<size_t>(kHologramGridVertices)));
    REQUIRE(HologramColumns(Waterfall3DQuality::Low) == 256);
    REQUIRE(HologramColumns(Waterfall3DQuality::Ultra) == 512);
}

TEST_CASE("Floor lift lowers where the holographic streaks start", "[gui][waterfall3d]") {
    REQUIRE(HologramSignalStart(0.0f) > HologramSignalStart(0.5f));
    REQUIRE(HologramSignalStart(0.5f) > HologramSignalStart(1.0f));
    REQUIRE(HologramSignalStart(1.0f) > 0.0f);
    REQUIRE(HologramSignalStart(7.0f) == HologramSignalStart(1.0f));
}

TEST_CASE("The holographic wall figures run from where streaks start to the top of the headroom", "[gui][waterfall3d]") {
    REQUIRE(std::abs(HologramDbAtHeight(1.0f, -135.0f, -75.0f, 0.0f) - (-135.0f + kHologramHeadroom * 60.0f)) < 0.01f);
    REQUIRE(std::abs(HologramDbAtHeight(0.0f, -135.0f, -75.0f, 0.0f) - (-135.0f + 0.22f * 60.0f)) < 0.01f);
    REQUIRE(HologramDbAtHeight(0.0f, -135.0f, -75.0f, 1.0f) < HologramDbAtHeight(0.0f, -135.0f, -75.0f, 0.0f));
    REQUIRE(HologramDbAtHeight(0.4f, -135.0f, -75.0f, 0.0f) < HologramDbAtHeight(0.7f, -135.0f, -75.0f, 0.0f));
    REQUIRE(HologramFrontY(1.0f, 0.55f) > HologramFrontY(0.0f, 0.55f));
}

TEST_CASE("Strong holographic signals keep rising above the top of the colour range", "[gui][waterfall3d]") {
    // The default 3D range. Before the headroom, -70, -55 and -45 dB were all the same (full) height.
    const float low = -130.0f, high = -80.0f;
    REQUIRE(HologramLevel(-90.0f, low, high) < HologramLevel(-80.0f, low, high));
    REQUIRE(HologramLevel(-80.0f, low, high) < HologramLevel(-70.0f, low, high));
    REQUIRE(HologramLevel(-70.0f, low, high) < HologramLevel(-55.0f, low, high));
    REQUIRE(HologramLevel(-55.0f, low, high) < HologramLevel(-45.0f, low, high));
    REQUIRE(HologramLevel(-20.0f, low, high) == 1.0f);
    REQUIRE(HologramLevel(-200.0f, low, high) == 0.0f);
    REQUIRE(HologramLevel(-60.0f, low, low) == 0.0f);

    // The history texture: the colour tops out at -80 dB, the height (alpha) does not.
    Waterfall3DHistory history(3, 1);
    history.Push({-80.0f, -60.0f, -45.0f});
    Waterfall3DHistory::Palette palette{};
    for (int i = 0; i < 256; ++i) palette[static_cast<size_t>(i)] = {static_cast<std::uint8_t>(i), 0, 0};
    const auto pixels = history.Pixels(low, high, palette);
    REQUIRE(pixels[0] == 255);
    REQUIRE(pixels[4] == 255);
    REQUIRE(pixels[3] < pixels[7]);
    REQUIRE(pixels[7] < pixels[11]);
}

TEST_CASE("Every pixel a holographic row covers has its own streak", "[gui][waterfall3d]") {
    for (const int width : {640, 1280, 1913, 2133, 2560, 3827}) {
        for (const float depth : {0.0f, 0.011f, 0.25f, 0.5f, 0.77f, 1.0f}) {
            INFO("width " << width << ", depth " << depth);
            const double scale = 1.0 / (1.0 + depth * (1.0 / kHologramFarWidth - 1.0));
            const auto across = HologramColumnPositions(512, width, depth);
            std::vector<int> pixels;
            for (const float u : across) {
                REQUIRE(u >= 0.0f);
                REQUIRE(u <= 1.0f);
                const double x = (width - scale * width) / 2.0 + u * scale * width;   // where the shader puts it
                REQUIRE(std::abs(x - std::floor(x) - 0.5) < 0.01);                    // the middle of a pixel
                pixels.push_back(static_cast<int>(std::floor(x)));
            }
            for (size_t i = 1; i < pixels.size(); ++i) REQUIRE(pixels[i] - pixels[i - 1] == 1);   // no gaps and none twice
            REQUIRE(std::abs(static_cast<double>(pixels.size()) - scale * width) <= 1.0);
        }
    }
    REQUIRE(HologramColumnPositions(5, 0) == std::vector<float>{0.0f, 0.25f, 0.5f, 0.75f, 1.0f});
    const auto built = HologramVertices(512, 4, 2000);
    REQUIRE(built.size() % 2 == 0);
    REQUIRE(built.back().u <= 1.0f);
}

TEST_CASE("The holographic brightness follows how tall the streaks are", "[gui][waterfall3d]") {
    // Short streaks (levels set high, or a quiet band) are drawn brighter; tall ones, which pile up, fainter.
    REQUIRE(HologramExposure(0.03f, 1.23f) > HologramExposure(0.15f, 1.23f));
    REQUIRE(HologramExposure(0.05f, 0.5f) > HologramExposure(0.05f, 1.9f));
    REQUIRE(HologramExposure(0.0f, 1.0f) == 0.85f);
    REQUIRE(HologramExposure(1.0f, 3.0f) == 0.075f);

    Waterfall3DHistory history(70, 8);
    REQUIRE(history.MeanSignalPart(-130.0f, -80.0f, 0.5f) == 0.0f);
    for (int row = 0; row < 8; ++row) history.Push(std::vector<float>(70, -90.0f));
    const float expected = HologramSignalPart(HologramLevel(-90.0f, -130.0f, -80.0f), 0.5f);
    REQUIRE(std::abs(history.MeanSignalPart(-130.0f, -80.0f, 0.5f) - expected) < 0.001f);
    REQUIRE(history.MeanSignalPart(-110.0f, -60.0f, 0.5f) < history.MeanSignalPart(-130.0f, -80.0f, 0.5f));
}

TEST_CASE("The dots style is its own choice with its own shader mode", "[gui][waterfall3d]") {
    REQUIRE(Waterfall3DMeshStyleFromInt(5) == Waterfall3DMeshStyle::Dots);
    REQUIRE(Waterfall3DShaderMode(Waterfall3DMeshStyle::Dots) == 4);
}

TEST_CASE("The history rows between two drawn rows are counted", "[gui][waterfall3d]") {
    REQUIRE(HologramRowStep(95, 96) == 1.0f);
    REQUIRE(HologramRowStep(512, 1) == 0.0f);
    // The shaders look through at most 13 rows: enough for the deepest history at the lowest quality.
    REQUIRE(HologramRowStep(512, ResolveMeshDimensions(Waterfall3DQuality::Low).rows) <= 12.0f);
}

TEST_CASE("Stacked lines are traces from the back to the front behind the same walls", "[gui][waterfall3d]") {
    REQUIRE(Waterfall3DMeshStyleFromInt(6) == Waterfall3DMeshStyle::StackedLines);
    REQUIRE(Waterfall3DShaderMode(Waterfall3DMeshStyle::StackedLines) == 5);

    const auto lines = StackedLineVertices(4, 3);
    REQUIRE(lines.size() == kHologramGridVertices + 3 * 3 * 2);   // three traces of three segments
    REQUIRE(lines[kHologramGridVertices].u == 0.0f);
    REQUIRE(lines[kHologramGridVertices].v == 4 * 2.0f + 1.0f);   // a line point at the back
    REQUIRE(lines.back().u == 1.0f);
    REQUIRE(lines.back().v == 4 * 2.0f);                          // and at the front

    // Only so many traces however many rows there are.
    REQUIRE(StackedLineVertices(4, 192).size() == kHologramGridVertices + kStackedLineCount * 3 * 2);
    REQUIRE(StackedLineVertices(1, 8).empty());
    for (const Waterfall3DQuality quality : {Waterfall3DQuality::Low, Waterfall3DQuality::Medium, Waterfall3DQuality::High, Waterfall3DQuality::Ultra})
        REQUIRE(ResolveMeshDimensions(quality).rows >= kStackedLineCount);
    REQUIRE(Waterfall3DVertices(Waterfall3DMeshStyle::Holographic, 4, 3).size() == HologramVertices(4, 3).size());
    REQUIRE(Waterfall3DVertices(Waterfall3DMeshStyle::StackedLines, 4, 3).size() == lines.size());
}
