#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "wide_zoom.hpp"

namespace wz = hl2::gui::widezoom;
using Catch::Approx;

TEST_CASE("wide zoom: the slider runs evenly from the usual view out to the whole overview") {
    CHECK(wz::ShownSpanHz(0, 5e6) == Approx(192000.0));
    CHECK(wz::ShownSpanHz(wz::kSliderMin, 5e6) == Approx(5e6));
    CHECK(wz::ShownSpanHz(-50, 5e6) == Approx(std::sqrt(192000.0 * 5e6)));
}

TEST_CASE("wide zoom: the view is centred on the tuned frequency and stays inside the overview") {
    const auto centred = wz::ShownWindow(14.1e6, 0.5, 1e6, 14.1e6, 5e6);
    CHECK(centred.loHz == Approx(13.6e6));
    CHECK(centred.hiHz == Approx(14.6e6));
    const auto panned = wz::ShownWindow(14.1e6, 1.0, 1e6, 14.1e6, 5e6);   // as far right as it goes
    CHECK(panned.hiHz == Approx(16.6e6));
    const auto all = wz::ShownWindow(14.1e6, 0.0, 8e6, 14.1e6, 5e6);
    CHECK(all.loHz == Approx(11.6e6));
    CHECK(all.hiHz == Approx(16.6e6));
}

TEST_CASE("wide zoom: a narrow signal is kept, in the column for its frequency") {
    std::vector<float> db(3333, -100.0f);
    db[1666] = -40.0f;   // the middle of the overview
    const auto columns = wz::Columns(db, 14.1e6, 5e6, {11.6e6, 16.6e6}, 800);
    REQUIRE(columns.size() == 800);
    const auto peak = std::max_element(columns.begin(), columns.end());
    CHECK(*peak == -40.0f);
    CHECK((peak - columns.begin()) >= 399);
    CHECK((peak - columns.begin()) <= 400);
    CHECK(wz::Floor(columns) == -100.0f);
}

TEST_CASE("wide zoom: more columns than points, and nothing to show") {
    const auto stretched = wz::Columns({-90.0f, -50.0f}, 0.0, 1000.0, {-500.0, 500.0}, 10);
    CHECK(stretched.front() == Approx(-88.0f));
    CHECK(stretched.back() == Approx(-52.0f));
    CHECK(std::is_sorted(stretched.begin(), stretched.end()));
    CHECK(wz::Columns({}, 0.0, 1000.0, {-500.0, 500.0}, 4) == std::vector<float>(4, 0.0f));
}

TEST_CASE("wide zoom: the picture moves part of the way to each new frame") {
    std::vector<float> shown;
    wz::Ease(shown, {-100.0f}, 0.0);
    CHECK(shown.front() == -100.0f);
    wz::Ease(shown, {-60.0f}, 21.0);
    CHECK(shown.front() > -100.0f);
    CHECK(shown.front() < -80.0f);
    wz::Ease(shown, {-60.0f}, 2000.0);
    CHECK(shown.front() == Approx(-60.0f));
}
