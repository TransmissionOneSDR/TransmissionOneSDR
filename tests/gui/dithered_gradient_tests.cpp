#include "dithered_gradient.hpp"

#include <cmath>
#include <set>
#include <vector>

#include <catch2/catch_test_macros.hpp>

using namespace hl2::gui;

namespace {
double RowMeanBlue(const QImage& image, int y) {
    double sum = 0.0;
    for (int x = 0; x < image.width(); ++x) sum += qBlue(image.pixel(x, y));
    return sum / image.width();
}
} // namespace

TEST_CASE("dither: the noise stays in 0 to 1 and is not constant", "[gui][dither]") {
    std::set<int> buckets;
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x) {
            const float n = DitherNoise(x, y);
            REQUIRE(n >= 0.0f);
            REQUIRE(n < 1.0f);
            buckets.insert(static_cast<int>(n * 10.0f));
        }
    CHECK(buckets.size() == 10);   // every tenth of the range is used
}

TEST_CASE("dither: a gentle gradient has the exact average colour on every row", "[gui][dither]") {
    // Black to blue 40 over 1000 rows: only 41 levels, so without dithering each is a flat stripe 24 rows tall.
    const std::vector<GradientStop> stops{{0.0, 0, 0, 0}, {1.0, 0, 0, 40}};
    const QImage image = MakeDitheredVerticalGradient(stops, QSize(256, 1000));
    REQUIRE(image.width() == 256);
    REQUIRE(image.height() == 1000);
    for (int y : {10, 137, 500, 733, 990}) {
        const double expected = 40.0 * (y + 0.5) / 1000.0;
        CHECK(std::fabs(RowMeanBlue(image, y) - expected) < 0.8);
    }
    // Neighbouring rows within a stripe differ in their pixels, so there is no flat band: a row in the middle of a "stripe" holds two levels.
    std::set<int> levels;
    for (int x = 0; x < image.width(); ++x) levels.insert(qBlue(image.pixel(x, 500)));
    CHECK(levels.size() >= 2);
    CHECK(levels.size() <= 3);   // triangular dither spreads a pixel over up to the three nearest levels
}

TEST_CASE("dither: flat colours stay exactly flat, and the ends are the end colours", "[gui][dither]") {
    const std::vector<GradientStop> flat{{0.0, 12, 34, 56}, {1.0, 12, 34, 56}};
    const QImage image = MakeDitheredVerticalGradient(flat, QSize(40, 40));
    for (int y = 0; y < 40; ++y)
        for (int x = 0; x < 40; ++x) CHECK(image.pixel(x, y) == qRgb(12, 34, 56));
    // A stop at 0.25 and one at 0.75: above the first and below the last the colour is held.
    const std::vector<GradientStop> held{{0.25, 200, 0, 0}, {0.75, 0, 0, 200}};
    const QImage h = MakeDitheredVerticalGradient(held, QSize(8, 100));
    CHECK(qRed(h.pixel(3, 2)) == 200);
    CHECK(qBlue(h.pixel(3, 97)) == 200);
}

TEST_CASE("dither: an empty list or size gives black or nothing", "[gui][dither]") {
    CHECK(MakeDitheredVerticalGradient({}, QSize(0, 5)).isNull());
    const QImage black = MakeDitheredVerticalGradient({}, QSize(4, 4));
    CHECK(black.pixel(2, 2) == qRgb(0, 0, 0));
}
