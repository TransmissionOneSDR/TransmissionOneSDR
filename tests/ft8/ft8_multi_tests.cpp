#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "hl2/ft8/ft8_multi.hpp"
#include "hl2/ft8/ft8_qso.hpp"

using namespace hl2::ft8;

namespace {

constexpr float kRate = 12000.0f;

struct Station {
    std::string call;
    float toneHz;
    double startSeconds;
    float level;
};

// One slot of audio: noise (standard deviation 0.1) plus each station's "CQ <call> FN20".
std::vector<float> BuildSlot(const std::vector<Station>& stations, double slotSeconds, bool ft4, unsigned seed) {
    std::vector<float> slot(static_cast<size_t>(slotSeconds * kRate), 0.0f);
    std::mt19937 rng(seed);
    std::normal_distribution<float> noise(0.0f, 0.1f);
    for (float& sample : slot) sample = noise(rng);
    for (const Station& station : stations) {
        const auto fields = BuildCqMessage(station.call, "FN20");
        const auto audio = ft4 ? SynthesizeFt4MessageAudio(fields, station.toneHz, kRate) : SynthesizeMessageAudio(fields, station.toneHz, kRate);
        REQUIRE(audio.has_value());
        const auto offset = static_cast<size_t>(station.startSeconds * kRate);
        for (size_t i = 0; i < audio->size() && offset + i < slot.size(); ++i) slot[offset + i] += station.level * (*audio)[i];
    }
    return slot;
}

std::set<std::string> Calls(const std::vector<SignalDecode>& decodes) {
    std::set<std::string> calls;
    for (const auto& d : decodes) calls.insert(d.fields.call2);
    return calls;
}

// Twelve stations across the passband, 220 Hz apart, starting at different times, from loud to weak.
std::vector<Station> Crowd() {
    const std::vector<std::string> names = {"K1JT", "K9AN", "W9XYZ", "G4JNT", "DL1ABC", "F5XYZ", "JA1AAA", "VK2DEF", "OH2GHI", "EA3JKL", "PY2MNO", "ZL1PQR"};
    std::vector<Station> out;
    for (size_t i = 0; i < names.size(); ++i)
        out.push_back({names[i], 300.0f + 220.0f * static_cast<float>(i) + 1.3f * static_cast<float>(i % 3),
                       0.5 + 0.11 * static_cast<double>(i % 5) - 0.2, 0.2f / (1.0f + 0.35f * static_cast<float>(i))});
    return out;
}

} // namespace

TEST_CASE("FT8: every station in a busy slot is decoded, loud and weak", "[ft8]") {
    const auto stations = Crowd();
    const auto slot = BuildSlot(stations, 15.0, false, 11);
    const auto began = std::chrono::steady_clock::now();
    const auto decodes = DecodeFt8Signals(slot, kRate, MultiDecodeOptions{});
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - began).count();
    WARN("FT8 busy slot: " << decodes.size() << " decodes in " << ms << " ms");
    const auto calls = Calls(decodes);
    for (const auto& station : stations) {
        INFO(station.call);
        CHECK(calls.count(station.call) == 1);
    }
    CHECK(decodes.size() == stations.size());   // each once, and nothing that was never sent
    for (size_t i = 1; i < decodes.size(); ++i) CHECK(decodes[i - 1].snrDb >= decodes[i].snrDb);
    for (const auto& d : decodes) {
        for (const auto& station : stations)
            if (station.call == d.fields.call2) {
                CHECK(std::abs(d.toneHz - station.toneHz) < 4.0);
                CHECK(std::abs(d.startSeconds - station.startSeconds) < 0.05);
            }
    }
}

TEST_CASE("FT8: a station starting late, as with a slow clock, is still decoded", "[ft8]") {
    const auto slot = BuildSlot({{"K1JT", 1210.0f, 1.9, 0.1f}}, 15.0, false, 3);
    CHECK(Calls(DecodeFt8Signals(slot, kRate, MultiDecodeOptions{})).count("K1JT") == 1);
}

TEST_CASE("FT4: every station in a busy slot is decoded", "[ft4]") {
    std::vector<Station> stations = {{"K1JT", 400.0f, 0.5, 0.2f}, {"K9AN", 700.0f, 0.4, 0.1f}, {"W9XYZ", 1100.0f, 0.7, 0.07f},
                                     {"G4JNT", 1500.0f, 0.5, 0.15f}, {"DL1ABC", 1900.0f, 0.3, 0.06f}, {"F5XYZ", 2400.0f, 0.6, 0.1f}};
    const auto slot = BuildSlot(stations, 7.5, true, 5);
    MultiDecodeOptions options;
    options.startMinSeconds = -0.5;
    options.startMaxSeconds = 1.5;
    options.timeStepSeconds = 0.012;
    const auto began = std::chrono::steady_clock::now();
    const auto decodes = DecodeFt4Signals(slot, kRate, options);
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - began).count();
    WARN("FT4 busy slot: " << decodes.size() << " decodes in " << ms << " ms");
    const auto calls = Calls(decodes);
    for (const auto& station : stations) {
        INFO(station.call);
        CHECK(calls.count(station.call) == 1);
    }
    CHECK(decodes.size() == stations.size());
}

TEST_CASE("FT8 and FT4: noise alone and silence give no decodes", "[ft8][ft4]") {
    for (unsigned seed = 100; seed < 112; ++seed) {
        INFO("seed " << seed);
        CHECK(DecodeFt8Signals(BuildSlot({}, 15.0, false, seed), kRate, MultiDecodeOptions{}).empty());
        MultiDecodeOptions ft4;
        ft4.startMinSeconds = -0.5;
        ft4.startMaxSeconds = 1.5;
        ft4.timeStepSeconds = 0.012;
        CHECK(DecodeFt4Signals(BuildSlot({}, 7.5, true, seed), kRate, ft4).empty());
    }
    CHECK(DecodeFt8Signals(std::vector<float>(180000, 0.0f), kRate, MultiDecodeOptions{}).empty());
    CHECK(DecodeFt8Signals({}, kRate, MultiDecodeOptions{}).empty());
}

// Not part of the normal run ("[.]"): how often a lone station is decoded at each signal-to-noise ratio (2500 Hz bandwidth).
TEST_CASE("FT8 and FT4: how weak a station can be decoded", "[.][sensitivity]") {
    for (const bool ft4 : {false, true}) {
        MultiDecodeOptions options;
        if (ft4) {
            options.startMinSeconds = -0.5;
            options.startMaxSeconds = 1.5;
            options.timeStepSeconds = 0.012;
        }
        for (int snr = -6; snr >= -22; snr -= 2) {
            // The tone's power is level^2 / 2; the noise (sigma 0.1 over 6000 Hz) has 0.01 * 2500 / 6000 in 2500 Hz.
            const float level = static_cast<float>(std::sqrt(2.0 * 0.01 * 2500.0 / 6000.0 * std::pow(10.0, snr / 10.0)));
            int heard = 0;
            for (unsigned trial = 0; trial < 20; ++trial) {
                const float tone = 700.0f + 61.7f * static_cast<float>(trial);
                const auto slot = BuildSlot({{"K1JT", tone, 0.4 + 0.013 * trial, level}}, ft4 ? 7.5 : 15.0, ft4, 500 + trial);
                const auto calls = Calls(ft4 ? DecodeFt4Signals(slot, kRate, options) : DecodeFt8Signals(slot, kRate, options));
                heard += static_cast<int>(calls.count("K1JT"));
            }
            WARN((ft4 ? "FT4 " : "FT8 ") << snr << " dB: " << heard << " of 20");
        }
    }
}

// Not part of the normal run: a crowded band, with stations on top of one another. Counts what is decoded, anything decoded
// that was never sent, and the time taken.
TEST_CASE("FT8 and FT4: a crowded band", "[.][crowded]") {
    const std::vector<std::string> first = {"K", "W", "G", "F", "DL", "EA", "VK", "OH", "PY", "ZL"};
    for (const bool ft4 : {false, true}) {
        MultiDecodeOptions options;
        if (ft4) {
            options.startMinSeconds = -0.5;
            options.startMaxSeconds = 1.5;
            options.timeStepSeconds = 0.012;
        }
        size_t sent = 0, heard = 0, wrong = 0;
        long long worstMs = 0, totalMs = 0;
        constexpr int kSlots = 12;
        for (unsigned trial = 0; trial < kSlots; ++trial) {
            std::mt19937 rng(900 + trial);
            std::uniform_real_distribution<float> tone(300.0f, 2700.0f), db(-14.0f, 12.0f);
            std::uniform_real_distribution<double> start(0.3, 0.9);
            std::vector<Station> stations;
            const int count = ft4 ? 18 : 35;
            for (int i = 0; i < count; ++i) {
                const std::string call = first[static_cast<size_t>(i) % first.size()] + std::to_string(1 + i / 10) + "A" +
                                         std::string(1, static_cast<char>('A' + i % 26)) + std::string(1, static_cast<char>('A' + (i * 7 + static_cast<int>(trial)) % 26));
                const float level = static_cast<float>(std::sqrt(2.0 * 0.01 * 2500.0 / 6000.0 * std::pow(10.0, db(rng) / 10.0)));
                stations.push_back({call, tone(rng), start(rng), level});
            }
            const auto slot = BuildSlot(stations, ft4 ? 7.5 : 15.0, ft4, 900 + trial);
            const auto began = std::chrono::steady_clock::now();
            const auto decodes = ft4 ? DecodeFt4Signals(slot, kRate, options) : DecodeFt8Signals(slot, kRate, options);
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - began).count();
            worstMs = std::max<long long>(worstMs, ms);
            totalMs += ms;
            const auto calls = Calls(decodes);
            sent += stations.size();
            size_t good = 0;
            for (const auto& s : stations) good += calls.count(s.call);
            heard += good;
            wrong += decodes.size() - good;
        }
        WARN((ft4 ? "FT4" : "FT8") << " crowded: " << heard << " of " << sent << " heard, " << wrong << " never sent, average "
             << totalMs / kSlots << " ms, worst " << worstMs << " ms");
    }
}
