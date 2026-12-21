#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <span>
#include <vector>

#include "hl2/freedv/rade_codec.hpp"

namespace {

constexpr size_t kBlock = 960; // 20 ms at 48 kHz

// Voice-like sound: a gliding pitch with harmonics under a slow syllable envelope.
std::vector<float> VoiceLike(int seconds) {
    std::vector<float> out(static_cast<size_t>(seconds) * 48000);
    double phase = 0.0;
    for (size_t i = 0; i < out.size(); ++i) {
        const double t = static_cast<double>(i) / 48000.0;
        phase += 2.0 * 3.14159265358979 * (120.0 + 30.0 * std::sin(t * 1.7)) / 48000.0;
        double v = 0.0;
        for (int h = 1; h <= 20; ++h) v += std::sin(phase * h) / h;
        out[i] = static_cast<float>(0.12 * v * (0.55 + 0.45 * std::sin(t * 11.0)));
    }
    return out;
}

std::vector<float> Transmit(const std::vector<float>& speech) {
    hl2::freedv::RadeEncoder encoder;
    std::vector<float> modem;
    for (size_t at = 0; at < speech.size(); at += kBlock)
        encoder.Process(std::span<const float>(speech.data() + at, std::min(kBlock, speech.size() - at)), modem);
    return modem;
}

struct Received {
    std::vector<float> speech;
    bool syncedAtEnd = false;
    float snrAtEnd = 0.0f;
};

Received Receive(hl2::freedv::RadeDecoder& decoder, const std::vector<float>& modem) {
    Received r;
    for (size_t at = 0; at < modem.size(); at += kBlock)
        decoder.Process(std::span<const float>(modem.data() + at, std::min(kBlock, modem.size() - at)), r.speech);
    r.syncedAtEnd = decoder.Status().synced;
    r.snrAtEnd = decoder.Status().snrDb;
    return r;
}

bool AllFinite(const std::vector<float>& v) { return std::all_of(v.begin(), v.end(), [](float s) { return std::isfinite(s); }); }

} // namespace

TEST_CASE("RADE V1 receives what RADE V1 transmits", "[freedv][rade]") {
    const auto modem = Transmit(VoiceLike(8));
    REQUIRE(modem.size() > 48000u * 7);

    hl2::freedv::RadeDecoder decoder;
    const auto r = Receive(decoder, modem);
    CHECK(r.syncedAtEnd);
    CHECK(r.snrAtEnd > 10.0f);
    CHECK(r.speech.size() > 48000u * 5);
    CHECK(AllFinite(r.speech));
    float peak = 0.0f;
    for (float s : r.speech) peak = std::max(peak, std::abs(s));
    CHECK(peak > 0.02f);
}

TEST_CASE("RADE V1 stays quiet on silence and receives after a reset", "[freedv][rade]") {
    hl2::freedv::RadeDecoder decoder;
    const auto quiet = Receive(decoder, std::vector<float>(48000 * 3, 0.0f));
    CHECK_FALSE(quiet.syncedAtEnd);
    CHECK(quiet.speech.empty());

    decoder.Reset();
    const auto r = Receive(decoder, Transmit(VoiceLike(6)));
    CHECK(r.syncedAtEnd);
    CHECK(r.speech.size() > 48000u * 3);
}

TEST_CASE("RADE V1 still receives after a sample that is not a number", "[freedv][rade]") {
    auto modem = Transmit(VoiceLike(8));
    modem[48000] = std::numeric_limits<float>::quiet_NaN();
    modem[48001] = std::numeric_limits<float>::infinity();

    hl2::freedv::RadeDecoder decoder;
    const auto r = Receive(decoder, modem);
    CHECK(r.syncedAtEnd);
    CHECK(std::isfinite(r.snrAtEnd));
    CHECK(AllFinite(r.speech));
}
