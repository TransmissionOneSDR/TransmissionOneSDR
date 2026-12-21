#include "hl2/cw/cw_skimmer.hpp"

#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>
#include <random>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

using hl2::cw::CwDecoder;
using hl2::cw::CwSkimmer;
using hl2::cw::SkimLine;

namespace {

constexpr double kRate = 192000.0;

// Key-down / key-up pattern of a text at `wpm`, one value per sample (1 = key down), with soft 4 ms edges like a real transmitter.
std::vector<float> KeyPattern(const std::string& text, double wpm, double leadSeconds) {
    const double dotSeconds = 1.2 / wpm;
    std::vector<float> key(static_cast<size_t>(leadSeconds * kRate), 0.0f);
    auto add = [&](double seconds, float value) { key.insert(key.end(), static_cast<size_t>(seconds * kRate), value); };
    for (char c : text) {
        if (c == ' ') { add(4 * dotSeconds, 0.0f); continue; } // with the 3-dot character gap before it, a 7-dot word gap
        const std::string pattern = CwDecoder::PatternOf(c);
        for (char e : pattern) {
            add((e == '.' ? 1 : 3) * dotSeconds, 1.0f);
            add(dotSeconds, 0.0f);
        }
        add(2 * dotSeconds, 0.0f);
    }
    // Soften the edges: a moving average 4 ms long.
    const size_t width = static_cast<size_t>(0.004 * kRate);
    std::vector<float> soft(key.size(), 0.0f);
    double sum = 0.0;
    for (size_t n = 0; n < key.size(); ++n) {
        sum += key[n];
        if (n >= width) sum -= key[n - width];
        soft[n] = static_cast<float>(sum / static_cast<double>(width));
    }
    return soft;
}

struct Station {
    double offsetHz;
    std::string text;
    double wpm;
    float amplitude;
};

void Synthesise(const std::vector<Station>& stations, double seconds, float noiseSigma, std::vector<float>& i, std::vector<float>& q) {
    const size_t total = static_cast<size_t>(seconds * kRate);
    i.assign(total, 0.0f);
    q.assign(total, 0.0f);
    std::mt19937 rng(7);
    std::normal_distribution<float> gauss(0.0f, noiseSigma);
    for (size_t n = 0; n < total; ++n) {
        i[n] = gauss(rng);
        q[n] = gauss(rng);
    }
    for (const auto& st : stations) {
        const std::vector<float> key = KeyPattern(st.text, st.wpm, 3.0);
        for (size_t n = 0; n < std::min(total, key.size()); ++n) {
            const double phase = 2.0 * std::numbers::pi * st.offsetHz * static_cast<double>(n) / kRate;
            i[n] += st.amplitude * key[n] * static_cast<float>(std::cos(phase));
            q[n] += st.amplitude * key[n] * static_cast<float>(std::sin(phase));
        }
    }
}

std::vector<SkimLine> Run(const std::vector<float>& i, const std::vector<float>& q) {
    CwSkimmer skimmer(kRate);
    std::vector<SkimLine> lines;
    for (size_t n = 0; n < i.size(); n += 4096) {
        const size_t count = std::min<size_t>(4096, i.size() - n);
        skimmer.Process(i.data() + n, q.data() + n, count);
        for (auto& line : skimmer.TakeLines()) lines.push_back(std::move(line));
    }
    return lines;
}

const SkimLine* Find(const std::vector<SkimLine>& lines, const std::string& word) {
    for (const auto& line : lines)
        if (line.text.find(word) != std::string::npos) return &line;
    return nullptr;
}

} // namespace

TEST_CASE("The CW skimmer decodes a station anywhere in the passband", "[cw][skimmer]") {
    std::vector<float> i, q;
    Synthesise({{12300.0, "CQ DE W1AW W1AW K", 18.0, 0.01f}}, 30.0, 0.01f, i, q);
    const auto lines = Run(i, q);
    const SkimLine* hit = Find(lines, "W1AW");
    REQUIRE(hit != nullptr);
    CHECK(std::abs(hit->offsetHz - 12300.0) < 150.0);
    CHECK(hit->wpm > 14.0);
    CHECK(hit->wpm < 24.0);
    CHECK(hit->snrDb > 15.0);
}

TEST_CASE("The CW skimmer decodes several stations at once", "[cw][skimmer]") {
    std::vector<float> i, q;
    Synthesise({{12300.0, "CQ DE W1AW W1AW K", 18.0, 0.01f},
                {-30000.0, "TEST DE K5ABC K5ABC", 25.0, 0.01f},
                {61500.0, "QRZ DE DL1XYZ", 15.0, 0.01f}},
               35.0, 0.01f, i, q);
    const auto lines = Run(i, q);
    std::string dump;
    for (const auto& l : lines) dump += std::to_string(static_cast<int>(l.offsetHz)) + " Hz, " + std::to_string(static_cast<int>(l.wpm)) + " wpm: " + l.text + "\n";
    INFO("decoded lines:\n" << dump);
    const SkimLine* a = Find(lines, "W1AW");
    const SkimLine* b = Find(lines, "K5ABC");
    const SkimLine* c = Find(lines, "DL1XYZ");
    REQUIRE(a != nullptr);
    REQUIRE(b != nullptr);
    REQUIRE(c != nullptr);
    CHECK(std::abs(a->offsetHz - 12300.0) < 150.0);
    CHECK(std::abs(b->offsetHz + 30000.0) < 150.0);
    CHECK(std::abs(c->offsetHz - 61500.0) < 150.0);
}

TEST_CASE("The CW skimmer stays quiet on noise and on a steady carrier", "[cw][skimmer]") {
    std::vector<float> i, q;
    Synthesise({}, 20.0, 0.01f, i, q);
    CHECK(Run(i, q).empty());

    // A carrier that never keys is not Morse.
    const size_t total = i.size();
    for (size_t n = 0; n < total; ++n) {
        const double phase = 2.0 * std::numbers::pi * 20000.0 * static_cast<double>(n) / kRate;
        i[n] += 0.02f * static_cast<float>(std::cos(phase));
        q[n] += 0.02f * static_cast<float>(std::sin(phase));
    }
    CHECK(Run(i, q).empty());
}

TEST_CASE("The CW skimmer forgets its signals on Reset", "[cw][skimmer]") {
    std::vector<float> i, q;
    Synthesise({{12300.0, "CQ DE W1AW W1AW K", 18.0, 0.01f}}, 8.0, 0.01f, i, q);
    CwSkimmer skimmer(kRate);
    skimmer.Process(i.data(), q.data(), i.size());
    skimmer.Reset();
    CHECK(skimmer.ActiveChannels() == 0);
    CHECK(skimmer.TakeLines().empty());
}
