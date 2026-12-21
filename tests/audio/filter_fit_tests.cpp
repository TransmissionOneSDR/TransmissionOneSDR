#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <numbers>
#include <random>
#include <vector>

#include "hl2/audio/filter_fit.hpp"

using hl2::audio::FilterFit;
using hl2::audio::FitSide;
using hl2::audio::FitStatus;

namespace {

constexpr double kRate = 192000.0;

// Tones standing for a station: every 100 Hz from `fromHz` to `toHz` above the tuned frequency (negative = below).
// It talks for `on` chunks out of every `period` (the default: half the time, in turns).
struct Band { double fromHz, toHz, amplitude; int period = 40, on = 20; };

FilterFit Listen(const std::vector<Band>& bands, double seconds = 3.0, double noise = 0.001) {
    struct Tone { double hz, amplitude, phase; int period, on; };
    std::mt19937 rng(7);
    std::uniform_real_distribution<double> angle(0.0, 2.0 * std::numbers::pi);
    std::vector<Tone> tones;
    for (const auto& b : bands)
        for (double f = b.fromHz; f <= b.toHz + 0.5; f += 100.0) tones.push_back({f, b.amplitude, angle(rng), b.period, b.on});

    FilterFit fit(kRate);
    std::normal_distribution<float> hiss(0.0f, static_cast<float>(noise));
    constexpr size_t kChunk = 4096;
    std::vector<float> i(kChunk), q(kChunk);
    const size_t chunks = static_cast<size_t>(seconds * kRate / kChunk);
    size_t sample = 0;
    for (size_t c = 0; c < chunks; ++c) {
        for (size_t n = 0; n < kChunk; ++n) { i[n] = hiss(rng); q[n] = hiss(rng); }
        // stations talk in turns, as speech does
        {
            for (const auto& t : tones) {
                if (static_cast<int>(c % static_cast<size_t>(t.period)) >= t.on) continue;
                const double w = -2.0 * std::numbers::pi * t.hz / kRate; // above the tuned frequency turns this way
                std::complex<double> v = std::polar(t.amplitude, w * static_cast<double>(sample) + t.phase);
                const std::complex<double> step = std::polar(1.0, w);
                for (size_t n = 0; n < kChunk; ++n) {
                    i[n] += static_cast<float>(v.real());
                    q[n] += static_cast<float>(v.imag());
                    v *= step;
                }
            }
        }
        sample += kChunk;
        fit.Add(i, q);
    }
    return fit;
}

} // namespace

TEST_CASE("FilterFit follows the width of an SSB station on the right side") {
    const auto fit = Listen({{200.0, 2700.0, 0.01}});
    const auto upper = fit.Measure(FitSide::Upper);
    REQUIRE(upper.status == FitStatus::Ok);
    CHECK(upper.widthHz >= 2750);
    CHECK(upper.widthHz <= 3050);
    CHECK(fit.Measure(FitSide::Lower).status == FitStatus::TooWeak);

    const auto lower = Listen({{-3500.0, -200.0, 0.01}}).Measure(FitSide::Lower);
    REQUIRE(lower.status == FitStatus::Ok);
    CHECK(lower.widthHz >= 3550);
    CHECK(lower.widthHz <= 3850);
}

TEST_CASE("FilterFit stops at a dip and leaves a neighbouring station out") {
    const auto result = Listen({{200.0, 2400.0, 0.01}, {3200.0, 5000.0, 0.03}}).Measure(FitSide::Upper);
    REQUIRE(result.status == FitStatus::Ok);
    CHECK(result.widthHz >= 2450);
    CHECK(result.widthHz <= 2750);
}

TEST_CASE("FilterFit keeps within sensible SSB limits") {
    const auto narrow = Listen({{300.0, 900.0, 0.01}}).Measure(FitSide::Upper);
    REQUIRE(narrow.status == FitStatus::Ok);
    CHECK(narrow.widthHz == 1800);
    const auto wide = Listen({{100.0, 5000.0, 0.01}}).Measure(FitSide::Upper);
    REQUIRE(wide.status == FitStatus::Ok);
    CHECK(wide.widthHz >= 5050);   // a wide (ESSB) station is followed
    CHECK(wide.widthHz <= 5350);
    const auto widest = Listen({{100.0, 7000.0, 0.01}}).Measure(FitSide::Upper);
    REQUIRE(widest.status == FitStatus::Ok);
    CHECK(widest.widthHz == 6000);
}

TEST_CASE("FilterFit says so when it cannot tell") {
    CHECK(Listen({}).Measure(FitSide::Upper).status == FitStatus::TooWeak);
    CHECK(Listen({{200.0, 2700.0, 0.01}}, 1.0).Measure(FitSide::Upper).status == FitStatus::NotEnoughData);
    CHECK(Listen({{200.0, 9000.0, 0.01}}).Measure(FitSide::Upper).status == FitStatus::NoClearEdge);
    // a strong offset at the tuned frequency, or only a whistle close to it, is not a station
    CHECK(Listen({{0.0, 0.0, 0.5}}).Measure(FitSide::Upper).status == FitStatus::TooWeak);
    CHECK(Listen({{200.0, 200.0, 0.05}}).Measure(FitSide::Upper).status == FitStatus::TooWeak);
    // only a station well off the tuned frequency
    CHECK(Listen({{2000.0, 4000.0, 0.01}}).Measure(FitSide::Upper).status == FitStatus::TooWeak);
}

TEST_CASE("FilterFit sizes an AM station from its sidebands, not its carrier") {
    const auto result = Listen({{0.0, 0.0, 0.3}, {-4000.0, -200.0, 0.008}, {200.0, 4000.0, 0.008}}).Measure(FitSide::Both);
    REQUIRE(result.status == FitStatus::Ok);
    CHECK(result.widthHz >= 8300);
    CHECK(result.widthHz <= 8700);
}

TEST_CASE("FilterFit searches where the IF shift has put the filter") {
    const auto fit = Listen({{1200.0, 3700.0, 0.01}});
    const auto result = fit.Measure(FitSide::Upper, 1000.0);
    REQUIRE(result.status == FitStatus::Ok);
    CHECK(result.widthHz >= 2750);
    CHECK(result.widthHz <= 3050);
}

TEST_CASE("CW fit holds the signal nearest the note, with room to drift") {
    const auto onNote = Listen({{600.0, 600.0, 0.02}}).MeasureCw(FitSide::Upper, 600.0);
    REQUIRE(onNote.status == FitStatus::Ok);
    CHECK(onNote.widthHz == FilterFit::kCwMinHz);

    const auto off = Listen({{750.0, 750.0, 0.02}}).MeasureCw(FitSide::Upper, 600.0);
    REQUIRE(off.status == FitStatus::Ok);
    CHECK(off.widthHz >= 450);
    CHECK(off.widthHz <= 600);

    // the lower side, and a stronger neighbour further from the note does not take it over
    const auto lower = Listen({{-600.0, -600.0, 0.01}, {-880.0, -880.0, 0.03}}).MeasureCw(FitSide::Lower, 600.0);
    REQUIRE(lower.status == FitStatus::Ok);
    CHECK(lower.widthHz <= 300);

    CHECK(Listen({}).MeasureCw(FitSide::Upper, 600.0).status == FitStatus::TooWeak);
    CHECK(Listen({{1500.0, 1500.0, 0.02}}).MeasureCw(FitSide::Upper, 600.0).status == FitStatus::TooWeak);
    CHECK(Listen({{600.0, 600.0, 0.02}}, 1.0).MeasureCw(FitSide::Upper, 600.0).status == FitStatus::NotEnoughData);
}

TEST_CASE("Data fit reaches the highest signal, across the gaps between signals") {
    const auto band = Listen({{300.0, 300.0, 0.02}, {900.0, 900.0, 0.005}, {1700.0, 1700.0, 0.01}, {2500.0, 2500.0, 0.002}}).MeasureData(FitSide::Upper);
    REQUIRE(band.status == FitStatus::Ok);
    CHECK(band.widthHz >= 2600);
    CHECK(band.widthHz <= 2900);

    // something far above, past a wide gap, is not taken in
    const auto lower = Listen({{-1000.0, -1000.0, 0.02}, {-3500.0, -3500.0, 0.02}}).MeasureData(FitSide::Lower);
    REQUIRE(lower.status == FitStatus::Ok);
    CHECK(lower.widthHz <= 1400);

    CHECK(Listen({}).MeasureData(FitSide::Upper).status == FitStatus::TooWeak);
    CHECK(Listen({{200.0, 6000.0, 0.01}}).MeasureData(FitSide::Upper).status == FitStatus::NoClearEdge);
}

TEST_CASE("FilterFit measures the noise share and strength of the passband") {
    const auto empty = Listen({}).Stats(50.0, 2750.0);
    REQUIRE(empty.valid);
    CHECK(empty.noiseShare > 0.8);
    CHECK(empty.snrDb < 3.0);
    const auto strong = Listen({{200.0, 2700.0, 0.01}}).Stats(50.0, 2750.0);
    REQUIRE(strong.valid);
    CHECK(strong.noiseShare < 0.01);
    CHECK(strong.snrDb > 35.0);
    const auto weak = Listen({{200.0, 2700.0, 0.0001}}).Stats(50.0, 2750.0);
    REQUIRE(weak.valid);
    CHECK(weak.snrDb > 6.0);
    CHECK(weak.snrDb < 14.0);
    CHECK(weak.noiseShare > 0.1);
    CHECK(weak.noiseShare < 0.4);
    // a notched whistle is not counted
    const auto fit = Listen({{1000.0, 1000.0, 0.005, 40, 40}});
    CHECK(fit.Stats(50.0, 2750.0).noiseShare < 0.01);
    const std::vector<double> notched{1000.0};
    CHECK(fit.Stats(50.0, 2750.0, notched).noiseShare > 0.8);
    CHECK_FALSE(Listen({}, 1.0).Stats(50.0, 2750.0).valid);
}

TEST_CASE("FilterFit hears steady whistles and nothing else") {
    CHECK(Listen({}).Whistles(150.0, 2750.0).empty());
    CHECK(Listen({{200.0, 2700.0, 0.01}}).Whistles(150.0, 2750.0).empty());   // speech comes and goes
    const auto alone = Listen({{1234.0, 1234.0, 0.02, 40, 40}}).Whistles(150.0, 2750.0);
    REQUIRE(alone.size() == 1);
    CHECK(std::abs(alone[0] - 1234.0) < 15.0);
    const auto over = Listen({{200.0, 2700.0, 0.01}, {1750.0, 1750.0, 0.1, 40, 40}}).Whistles(150.0, 2750.0);
    REQUIRE(over.size() == 1);
    CHECK(std::abs(over[0] - 1750.0) < 25.0);
    const auto two = Listen({{-900.0, -900.0, 0.02, 40, 40}, {-1200.0, -1200.0, 0.05, 40, 40}}).Whistles(-2750.0, -150.0);
    REQUIRE(two.size() == 2);
    CHECK(std::abs(two[0] + 1200.0) < 15.0);   // strongest first
    CHECK(std::abs(two[1] + 900.0) < 15.0);
    CHECK(Listen({{4000.0, 4000.0, 0.02, 40, 40}}).Whistles(150.0, 2750.0).empty());   // outside the passband
}
