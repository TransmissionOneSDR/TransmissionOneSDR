#include <catch2/catch_test_macros.hpp>

#include <cmath>

#include "hl2/wdsp/puresignal_capture.hpp"

using namespace hl2::wdsp;

namespace {
constexpr double kPi = 3.14159265358979323846;
// A two-tone signal, 700 Hz + 1900 Hz at 192 kHz, complex baseband.
std::vector<Iq> TwoTone(size_t n, double amp, int delaySamples = 0, double distortion = 0.0) {
    std::vector<Iq> v(n);
    for (size_t i = 0; i < n; ++i) {
        const double t = (static_cast<double>(i) - delaySamples) / 192000.0;
        const Iq s(static_cast<float>(0.5 * (std::cos(2 * kPi * 700 * t) + std::cos(2 * kPi * 1900 * t))),
                   static_cast<float>(0.5 * (std::sin(2 * kPi * 700 * t) + std::sin(2 * kPi * 1900 * t))));
        const float m = std::abs(s);
        v[i] = s * static_cast<float>(amp) * (1.0f + static_cast<float>(distortion) * m);   // a little amplifier-like compression or expansion
    }
    return v;
}
}

TEST_CASE("Capture ignores everything while not transmitting, and stops when full", "[puresignal][capture]") {
    FeedbackCapture c(1000);
    const auto a = TwoTone(500, 0.2);
    c.Feed(a, a, false);
    CHECK(c.Size() == 0);
    c.Feed(a, a, true);
    c.Feed(a, a, true);
    c.Feed(a, a, true);
    CHECK(c.Size() == 1000);
    CHECK(c.Full());
    const std::vector<Iq> shorter(100, Iq(1, 0));
    FeedbackCapture d(1000);
    d.Feed(a, shorter, true);
    CHECK(d.Size() == 100);    // the shorter of the two
}

TEST_CASE("A short capture is refused with a plain message", "[puresignal][capture]") {
    FeedbackCapture c(100000);
    const auto a = TwoTone(1000, 0.2);
    c.Feed(a, a, true);
    const auto r = c.Analyse();
    CHECK(r.verdict == FeedbackReport::Verdict::TooFewSamples);
    CHECK(r.text.find("Too little data") != std::string::npos);
}

TEST_CASE("Matching feedback streams are recognised and the delay is measured", "[puresignal][capture]") {
    FeedbackCapture c(60000);
    const auto reference = TwoTone(60000, 0.233);
    const auto coupler = TwoTone(60000, 0.05, /*delaySamples=*/40, /*distortion=*/0.1);   // weaker, 40 samples late, slightly distorted
    c.Feed(coupler, reference, true);
    const auto r = c.Analyse();
    CHECK(r.verdict == FeedbackReport::Verdict::LooksOk);
    CHECK(r.envelopeCorrelation > 0.9);
    CHECK(r.bestLagSamples == 40);
    CHECK(std::abs(r.bestLagMicroseconds - 40.0 / 192000.0 * 1e6) < 0.01);
    CHECK(r.peakReference > r.peakCoupler);
    CHECK(r.text.find("Looks right") != std::string::npos);
}

TEST_CASE("A silent receiver is named, reference first", "[puresignal][capture]") {
    const auto tone = TwoTone(40000, 0.2);
    const std::vector<Iq> silence(40000, Iq(0, 0));
    FeedbackCapture noRef(40000);
    noRef.Feed(tone, silence, true);
    CHECK(noRef.Analyse().verdict == FeedbackReport::Verdict::NoReference);
    FeedbackCapture noCoupler(40000);
    noCoupler.Feed(silence, tone, true);
    CHECK(noCoupler.Analyse().verdict == FeedbackReport::Verdict::NoCoupler);
}

TEST_CASE("Unrelated or steady signals do not count as matching", "[puresignal][capture]") {
    FeedbackCapture c(60000);
    const auto reference = TwoTone(60000, 0.2);
    const std::vector<Iq> steady(60000, Iq(0.3f, 0.0f));   // a single steady carrier: its envelope carries no pattern to match
    c.Feed(steady, reference, true);
    CHECK(c.Analyse().verdict == FeedbackReport::Verdict::Mismatch);
    FeedbackCapture d(60000);
    std::vector<Iq> other(60000);
    for (size_t i = 0; i < other.size(); ++i) other[i] = Iq(static_cast<float>(0.2 * std::cos(2 * kPi * 3100 * static_cast<double>(i) / 192000.0)), 0.0f);
    d.Feed(other, reference, true);
    CHECK(d.Analyse().verdict == FeedbackReport::Verdict::Mismatch);
}

TEST_CASE("Receivers carrying the very same signal are called identical, not a good match", "[puresignal][capture]") {
    // The real first run: receivers 3 and 4 gave the same waveform at a tiny level.
    FeedbackCapture c(80000);
    const auto same = TwoTone(80000, 0.005);
    c.Feed(same, same, true);
    const auto r = c.Analyse();
    CHECK(r.verdict == FeedbackReport::Verdict::Identical);
    REQUIRE_FALSE(r.pairs.empty());
    CHECK(r.pairs.back().identical);
    CHECK(r.text.find("SAME signal") != std::string::npos);
    CHECK(r.text.find("IDENTICAL") != std::string::npos);
}

TEST_CASE("All four receivers are recorded and compared, the first 0.1 s is skipped", "[puresignal][capture]") {
    FeedbackCapture c(80000);
    const auto rx1 = TwoTone(80000, 0.01);
    const auto rx2 = TwoTone(80000, 0.02, 7);
    const auto coupler = TwoTone(80000, 0.05, 40, 0.1);
    const auto reference = TwoTone(80000, 0.233);
    c.FeedAll({rx1, rx2, coupler, reference}, true);
    c.FeedAll({rx1}, true);            // fewer than four receivers: ignored
    CHECK(c.Size() == 80000);
    const auto r = c.Analyse();
    CHECK(r.samples == 80000 - 19200);
    CHECK(r.receiver[0].peak < r.receiver[1].peak);
    CHECK(r.receiver[3].peak > r.receiver[2].peak);
    CHECK(r.pairs.size() == 6);        // every pair of the four non-silent receivers
    CHECK(r.verdict == FeedbackReport::Verdict::LooksOk);
    CHECK(r.bestLagSamples == 40);
}

TEST_CASE("The magnitude CSV starts in the middle of the capture", "[puresignal][capture]") {
    FeedbackCapture c(100);
    std::vector<Iq> a(100);
    for (size_t i = 0; i < a.size(); ++i) a[i] = Iq(static_cast<float>(i), 0);
    c.FeedAll({a, a, a, a}, true);
    const auto csv = c.MagnitudeCsv(10);
    CHECK(csv.rfind("index,rx1,rx2,rx3,rx4\n45,45,45,45,45\n46,46,46,46,46\n", 0) == 0);
}
