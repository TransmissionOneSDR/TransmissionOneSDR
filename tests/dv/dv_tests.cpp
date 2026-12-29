#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>
#include <numbers>
#include <string_view>
#include <thread>
#include <vector>

#include "hl2/dv/voice_decoder.hpp"

namespace {

// 192 kHz I/Q (the application's orientation) carrying a repeating symbol pattern at 4800 symbols a second.
void Modulate(std::string_view pattern, double deviationHz, int repeats, std::vector<float>& i, std::vector<float>& q) {
    double phase = 0.0;
    for (int r = 0; r < repeats; ++r)
        for (const char c : pattern)
            for (int k = 0; k < 40; ++k) {
                phase += 2.0 * std::numbers::pi * (c == '1' ? deviationHz : -deviationHz) / 192000.0;
                i.push_back(static_cast<float>(0.5 * std::cos(phase)));
                q.push_back(static_cast<float>(-0.5 * std::sin(phase)));
            }
}

} // namespace

TEST_CASE("Digital voice decoder finds DMR sync and runs one at a time", "[dv]") {
    if (!hl2::dv::VoiceDecoder::Available()) SKIP("built without the decoder sources");
    if (!hl2::dv::kHasDmr) SKIP("built without DMR voice");
    std::vector<float> i, q;
    // A base-station data burst: filler, then the sync word, over and over.
    Modulate("131313131313" "313333111331131131331131" "113311331133", 1944.0, 200, i, q);

    hl2::dv::VoiceDecoder decoder;
    REQUIRE(decoder.Start(hl2::dv::Mode::Dmr));
    hl2::dv::VoiceDecoder second;
    CHECK_FALSE(second.Start(hl2::dv::Mode::Dstar));

    bool found = false;
    std::vector<float> audio(256);
    for (std::size_t at = 0; at + 1024 <= i.size() && !found; at += 1024) {
        decoder.Process({i.data() + at, 1024}, {q.data() + at, 1024}, audio);
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        found = decoder.CurrentStatus() == hl2::dv::Status::DmrData;
    }
    CHECK(found);
    decoder.Stop();
    CHECK_FALSE(decoder.Running());
    CHECK(second.Start(hl2::dv::Mode::Dstar));   // free again, and stopping while it waits for samples returns
}

TEST_CASE("Digital voice decoder starts D-STAR, and DMR only where it is built in", "[dv]") {
    if (!hl2::dv::VoiceDecoder::Available()) SKIP("built without the decoder sources");
    hl2::dv::VoiceDecoder decoder;
    CHECK(decoder.Start(hl2::dv::Mode::Dstar));
    decoder.Stop();
    CHECK(decoder.Start(hl2::dv::Mode::Dmr) == hl2::dv::kHasDmr);
}
