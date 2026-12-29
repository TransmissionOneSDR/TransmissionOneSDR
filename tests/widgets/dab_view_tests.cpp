// The DAB window's badges and programme types.
#include <cmath>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "../../app/hl2_gui/dab_eq.hpp"
#include "../../app/hl2_gui/dab_view.hpp"

TEST_CASE("A DAB station's badge letters and programme type", "[dabview]") {
    using namespace hl2::gui;
    CHECK(DabInitials("BBC Radio 4") == "R4");
    CHECK(DabInitials("Cool FM") == "CF");
    CHECK(DabInitials("U105") == "U1");
    CHECK(DabInitials("   ") == "?");
    CHECK(DabColour("Cool FM") == DabColour("cool fm "));
    CHECK(DabGenre(1) == "News");
    CHECK(DabGenre(10) == "Pop music");
    CHECK(DabGenre(0).isEmpty());
    CHECK(DabGenre(31).isEmpty());
}

TEST_CASE("DAB's equaliser boosts its band, keeps headroom and leaves flat sound alone", "[dabview]") {
    using namespace hl2::gui;
    const auto level = [](DabEq& eq, double hz) {
        std::vector<float> s(96000);
        for (std::size_t n = 0; n < s.size() / 2; ++n) s[2 * n] = s[2 * n + 1] = static_cast<float>(0.2 * std::sin(6.283185307179586 * hz * n / 48000.0));
        eq.Process(s, 48000);
        double sum = 0;
        for (std::size_t n = s.size() / 2; n < s.size(); ++n) sum += s[n] * s[n];
        return std::sqrt(sum / (s.size() / 2));
    };
    DabEq flat;
    const double plain = level(flat, 1000);
    CHECK(plain == Catch::Approx(0.2 / std::sqrt(2.0)).epsilon(0.001));
    DabEq boosted;
    boosted.SetGains({0, 0, 0, 0, 0, 12, 0, 0, 0, 0});
    CHECK(level(boosted, 1000) == Catch::Approx(plain).epsilon(0.02));   // +12 dB, less the same headroom
    CHECK(level(boosted, 62) == Catch::Approx(plain / 3.981).epsilon(0.05));
}
