#include <atomic>
#include <cmath>
#include <cstring>
#include <limits>
#include <numbers>
#include <random>
#include <thread>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "hl2/tci/tci_audio_stream.hpp"
#include "hl2/tci/tci_tx_audio.hpp"

using namespace hl2::tci;
using Catch::Approx;

namespace {

// A TX_AUDIO_STREAM block as a client would send it.
std::vector<uint8_t> TxBlock(uint32_t rate, TciSampleType fmt, uint32_t channels, const std::vector<uint8_t>& payload, uint32_t length,
                             TciStreamType type = TciStreamType::TxAudio, uint32_t receiver = 0) {
    return BuildStreamBlockRaw(receiver, rate, fmt, type, channels, length, payload.data(), payload.size());
}

std::vector<uint8_t> Bytes(const void* p, size_t n) { auto* b = static_cast<const uint8_t*>(p); return {b, b + n}; }

std::vector<float> Tone(double f, double rate, double amp, size_t n) {
    std::vector<float> s(n);
    for (size_t k = 0; k < n; k++) s[k] = static_cast<float>(amp * std::sin(2.0 * std::numbers::pi * f * static_cast<double>(k) / rate));
    return s;
}

double Rms(const std::vector<float>& s, size_t from) {
    double sum = 0.0;
    for (size_t k = from; k < s.size(); k++) sum += static_cast<double>(s[k]) * s[k];
    return std::sqrt(sum / static_cast<double>(s.size() - from));
}

// Amplitude of the component at `f` Hz (Goertzel, normalised so a sine of amplitude A gives A).
double AmplitudeAt(const std::vector<float>& s, double f, double rate, size_t from) {
    const double w = 2.0 * std::numbers::pi * f / rate;
    const double c = 2.0 * std::cos(w);
    double s1 = 0.0, s2 = 0.0;
    for (size_t k = from; k < s.size(); k++) { const double s0 = s[k] + c * s1 - s2; s2 = s1; s1 = s0; }
    const double power = s1 * s1 + s2 * s2 - c * s1 * s2;
    return 2.0 * std::sqrt(std::max(power, 0.0)) / static_cast<double>(s.size() - from);
}

} // namespace

TEST_CASE("ParseTxAudioBlock decodes int16, sign and full scale included", "[tci][txaudio]") {
    const int16_t v[] = {0, 16384, -16384, 32767, -32768};
    const auto blk = TxBlock(48000, TciSampleType::Int16, 1, Bytes(v, sizeof(v)), 5);
    const auto p = ParseTxAudioBlock(blk.data(), blk.size());
    REQUIRE(p.error == TxAudioError::None);
    REQUIRE(p.sampleRate == 48000);
    REQUIRE(p.mono.size() == 5);
    REQUIRE(p.mono[0] == 0.0f);
    REQUIRE(p.mono[1] == Approx(0.5f));
    REQUIRE(p.mono[2] == Approx(-0.5f));
    REQUIRE(p.mono[3] == Approx(1.0f).epsilon(1e-4));
    REQUIRE(p.mono[4] == -1.0f);
}

TEST_CASE("ParseTxAudioBlock decodes int24 with correct sign extension", "[tci][txaudio]") {
    const std::vector<uint8_t> payload = {0xFF, 0xFF, 0x7F,   // +8388607
                                          0x00, 0x00, 0x80,   // -8388608
                                          0x00, 0x00, 0x40,   // +4194304 = 0.5
                                          0x00, 0x00, 0xC0};  // -4194304 = -0.5
    const auto blk = TxBlock(24000, TciSampleType::Int24, 1, payload, 4);
    const auto p = ParseTxAudioBlock(blk.data(), blk.size());
    REQUIRE(p.error == TxAudioError::None);
    REQUIRE(p.mono[0] == Approx(1.0f).epsilon(1e-6));
    REQUIRE(p.mono[1] == -1.0f);
    REQUIRE(p.mono[2] == Approx(0.5f));
    REQUIRE(p.mono[3] == Approx(-0.5f));
}

TEST_CASE("ParseTxAudioBlock decodes int32 and float32, and sanitises floats", "[tci][txaudio]") {
    const int32_t i32[] = {0, 1073741824, -1073741824};
    const auto b1 = TxBlock(48000, TciSampleType::Int32, 1, Bytes(i32, sizeof(i32)), 3);
    const auto p1 = ParseTxAudioBlock(b1.data(), b1.size());
    REQUIRE(p1.error == TxAudioError::None);
    REQUIRE(p1.mono[1] == Approx(0.5f));
    REQUIRE(p1.mono[2] == Approx(-0.5f));

    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    const float f32[] = {0.25f, 2.0f, -3.0f, nan, inf, -inf};
    const auto b2 = TxBlock(48000, TciSampleType::Float32, 1, Bytes(f32, sizeof(f32)), 6);
    const auto p2 = ParseTxAudioBlock(b2.data(), b2.size());
    REQUIRE(p2.error == TxAudioError::None);
    REQUIRE(p2.mono[0] == 0.25f);
    REQUIRE(p2.mono[1] == 1.0f);   // clipped, not passed through
    REQUIRE(p2.mono[2] == -1.0f);
    REQUIRE(p2.mono[3] == 0.0f);   // NaN -> silence
    REQUIRE(p2.mono[4] == 0.0f);   // Inf -> silence
    REQUIRE(p2.mono[5] == 0.0f);
}

TEST_CASE("ParseTxAudioBlock averages stereo down to mono", "[tci][txaudio]") {
    const float f[] = {0.5f, -0.5f,   // -> 0
                       0.25f, 0.25f,  // -> 0.25
                       1.0f, 0.0f};   // -> 0.5
    const auto blk = TxBlock(48000, TciSampleType::Float32, 2, Bytes(f, sizeof(f)), 6);
    const auto p = ParseTxAudioBlock(blk.data(), blk.size());
    REQUIRE(p.error == TxAudioError::None);
    REQUIRE(p.mono.size() == 3);
    REQUIRE(p.mono[0] == Approx(0.0f).margin(1e-7));
    REQUIRE(p.mono[1] == Approx(0.25f));
    REQUIRE(p.mono[2] == Approx(0.5f));
}

TEST_CASE("ParseTxAudioBlock rejects malformed blocks whole, with the right reason", "[tci][txaudio]") {
    const float ok[] = {0.1f, 0.2f, 0.3f, 0.4f};
    const auto good = Bytes(ok, sizeof(ok));
    auto expect = [](const std::vector<uint8_t>& b, TxAudioError e) {
        const auto p = ParseTxAudioBlock(b.data(), b.size());
        REQUIRE(p.error == e);
        REQUIRE(p.mono.empty());
    };
    // sanity: the good one parses
    { const auto b = TxBlock(48000, TciSampleType::Float32, 1, good, 4); REQUIRE(ParseTxAudioBlock(b.data(), b.size()).error == TxAudioError::None); }

    expect(TxBlock(48000, TciSampleType::Float32, 1, good, 4, TciStreamType::Iq), TxAudioError::WrongType);
    expect(TxBlock(48000, TciSampleType::Float32, 1, good, 4, TciStreamType::RxAudio), TxAudioError::WrongType);
    expect(TxBlock(48000, TciSampleType::Float32, 1, good, 4, TciStreamType::TxAudio, 1), TxAudioError::WrongReceiver);
    for (uint32_t r : {0u, 8001u, 16000u, 44100u, 96000u, 0xFFFFFFFFu}) expect(TxBlock(r, TciSampleType::Float32, 1, good, 4), TxAudioError::BadRate);
    expect(TxBlock(48000, static_cast<TciSampleType>(4), 1, good, 4), TxAudioError::BadFormat);
    expect(TxBlock(48000, static_cast<TciSampleType>(0xFFFFFFFFu), 1, good, 4), TxAudioError::BadFormat);
    for (uint32_t c : {0u, 3u, 7u, 0xFFFFFFFFu}) expect(TxBlock(48000, TciSampleType::Float32, c, good, 4), TxAudioError::BadChannels);
    expect(TxBlock(48000, TciSampleType::Float32, 1, good, 0), TxAudioError::BadLength);          // length zero
    expect(TxBlock(48000, TciSampleType::Float32, 2, good, 3), TxAudioError::BadLength);          // not whole frames
    expect(TxBlock(48000, TciSampleType::Float32, 1, good, 0xFFFFFFFFu), TxAudioError::BadLength); // absurd length
    expect(TxBlock(48000, TciSampleType::Float32, 1, good, 16385), TxAudioError::BadLength);
    expect(TxBlock(48000, TciSampleType::Float32, 1, good, 3), TxAudioError::SizeMismatch);        // says 3, carries 4
    expect(TxBlock(48000, TciSampleType::Float32, 1, good, 5), TxAudioError::SizeMismatch);        // says 5, carries 4
    expect(TxBlock(48000, TciSampleType::Int16, 1, good, 4), TxAudioError::SizeMismatch);         // int16 x4 = 8 bytes, has 16
    { auto b = TxBlock(48000, TciSampleType::Float32, 1, good, 4); b.push_back(0); expect(b, TxAudioError::SizeMismatch); } // trailing byte
    { auto b = TxBlock(48000, TciSampleType::Float32, 1, good, 4); b.pop_back(); expect(b, TxAudioError::SizeMismatch); }   // truncated
    expect(std::vector<uint8_t>(63, 0), TxAudioError::TooShort);
    expect(std::vector<uint8_t>{}, TxAudioError::TooShort);
    REQUIRE(ParseTxAudioBlock(nullptr, 100).error == TxAudioError::TooShort);
}

TEST_CASE("ParseTxAudioBlock accepts a full-size block and refuses one byte more", "[tci][txaudio]") {
    // 4096 float32 = exactly 16384 data bytes.
    std::vector<float> f(4096, 0.1f);
    const auto full = TxBlock(48000, TciSampleType::Float32, 1, Bytes(f.data(), f.size() * 4), 4096);
    REQUIRE(ParseTxAudioBlock(full.data(), full.size()).error == TxAudioError::None);
    // 4097 samples would be 16388 bytes - beyond the spec's block limit.
    std::vector<uint8_t> raw(kTciStreamHeaderBytes + 16388, 0);
    const uint32_t hdr[8] = {0, 48000, 3, 0, 0, 4097, 2, 1};
    std::memcpy(raw.data(), hdr, sizeof(hdr));
    REQUIRE(ParseTxAudioBlock(raw.data(), raw.size()).error != TxAudioError::None);
}

TEST_CASE("ParseTxAudioBlock survives random garbage: never crashes, and only ever returns clean audio", "[tci][txaudio]") {
    std::mt19937 rng(1234);
    int accepted = 0;
    for (int iter = 0; iter < 5000; iter++) {
        std::vector<uint8_t> b(rng() % 400);
        for (auto& x : b) x = static_cast<uint8_t>(rng());
        if (b.size() >= 32 && (iter % 2) == 0) { // half the time make the header plausible so deeper checks run
            const uint32_t rates[] = {8000, 12000, 24000, 48000};
            const uint32_t recv = 0, rate = rates[rng() % 4], fmt = rng() % 4, chan = 1 + rng() % 2, type = 2;
            std::memcpy(b.data() + 0, &recv, 4); std::memcpy(b.data() + 4, &rate, 4); std::memcpy(b.data() + 8, &fmt, 4);
            std::memcpy(b.data() + 24, &type, 4); std::memcpy(b.data() + 28, &chan, 4);
            if (b.size() >= 64) { const uint32_t len = static_cast<uint32_t>((b.size() - 64) / (fmt == 0 ? 2 : fmt == 1 ? 3 : 4)); std::memcpy(b.data() + 20, &len, 4); }
        }
        const auto p = ParseTxAudioBlock(b.data(), b.size());
        if (p.error == TxAudioError::None) {
            accepted++;
            REQUIRE_FALSE(p.mono.empty());
            for (float v : p.mono) { REQUIRE(std::isfinite(v)); REQUIRE(std::abs(v) <= 1.0f); }
        } else {
            REQUIRE(p.mono.empty());
        }
    }
    REQUIRE(accepted > 0); // the plausible headers did get through, so the deeper paths were exercised
}

TEST_CASE("AudioUpsampler at 48 kHz is a plain copy; unsupported rates are invalid", "[tci][txaudio]") {
    AudioUpsampler u(48000);
    REQUIRE(u.Valid());
    const auto in = Tone(1000, 48000, 0.5, 333);
    std::vector<float> out;
    u.Process(in.data(), in.size(), out);
    REQUIRE(out == in);
    for (int r : {0, 8001, 16000, 44100, 96000}) REQUIRE_FALSE(AudioUpsampler(r).Valid());
}

TEST_CASE("AudioUpsampler makes exactly factor-times as many samples", "[tci][txaudio]") {
    for (auto [rate, factor] : {std::pair{8000, 6}, std::pair{12000, 4}, std::pair{24000, 2}}) {
        AudioUpsampler u(rate);
        const auto in = Tone(1000, rate, 0.5, 1000);
        std::vector<float> out;
        u.Process(in.data(), in.size(), out);
        REQUIRE(out.size() == in.size() * static_cast<size_t>(factor));
    }
}

TEST_CASE("AudioUpsampler keeps in-band tones at unity gain", "[tci][txaudio]") {
    struct Case { int rate; double hz; };
    for (const auto& c : {Case{8000, 1000}, Case{8000, 3000}, Case{12000, 2000}, Case{24000, 5000}}) {
        INFO("rate " << c.rate << " tone " << c.hz);
        AudioUpsampler u(c.rate);
        const auto in = Tone(c.hz, c.rate, 0.5, static_cast<size_t>(c.rate)); // one second
        std::vector<float> out;
        u.Process(in.data(), in.size(), out);
        REQUIRE(Rms(out, 2000) == Approx(0.5 / std::numbers::sqrt2).epsilon(0.01));
        REQUIRE(AmplitudeAt(out, c.hz, 48000, 2000) == Approx(0.5).epsilon(0.02)); // and it is at the right frequency
    }
}

TEST_CASE("AudioUpsampler suppresses the spectral images that zero-stuffing creates", "[tci][txaudio]") {
    // A 1 kHz tone at 8 kHz has images at 7, 9, 15, 17 ... kHz in the 48 kHz output; they must be far below the tone.
    AudioUpsampler u(8000);
    const auto in = Tone(1000, 8000, 0.5, 8000);
    std::vector<float> out;
    u.Process(in.data(), in.size(), out);
    const double tone = AmplitudeAt(out, 1000, 48000, 2000);
    for (double image : {7000.0, 9000.0, 15000.0, 17000.0}) {
        INFO("image at " << image << " Hz");
        REQUIRE(AmplitudeAt(out, image, 48000, 2000) < tone * 0.001); // better than -60 dB
    }
}

TEST_CASE("AudioUpsampler output does not depend on how the input is chunked", "[tci][txaudio]") {
    const auto in = Tone(777, 8000, 0.4, 5003);
    auto run = [&](const std::vector<size_t>& chunks) {
        AudioUpsampler u(8000);
        std::vector<float> all;
        size_t pos = 0;
        for (size_t n : chunks) { u.Process(in.data() + pos, n, all); pos += n; }
        return all;
    };
    const auto whole = run({5003});
    const std::vector<size_t> oddChunks = {1, 2, 7, 1000, 1, 3, 3980, 2, 1, 6};
    size_t oddTotal = 0;
    for (size_t c : oddChunks) oddTotal += c;
    REQUIRE(oddTotal == in.size()); // guard: the chunks must cover the input exactly, never past its end
    const auto odd = run(oddChunks);
    REQUIRE(whole.size() == 5003 * 6);
    REQUIRE(odd == whole);
}

TEST_CASE("AudioUpsampler::Reset returns to a clean filter state", "[tci][txaudio]") {
    const auto in = Tone(500, 12000, 0.3, 700);
    AudioUpsampler a(12000), b(12000);
    std::vector<float> junk;
    a.Process(in.data(), 333, junk);
    a.Reset();
    std::vector<float> oa, ob;
    a.Process(in.data(), in.size(), oa);
    b.Process(in.data(), in.size(), ob);
    REQUIRE(oa == ob);
}

TEST_CASE("RemoteTxAudioBuffer is a FIFO that pads underruns with silence", "[tci][txaudio]") {
    RemoteTxAudioBuffer buf(1000);
    const float in[] = {1, 2, 3, 4, 5};
    REQUIRE(buf.Push(in, 5) == 0);
    REQUIRE(buf.Buffered() == 5);
    float out[8];
    REQUIRE(buf.Pull(out, 3) == 3);
    REQUIRE(out[0] == 1); REQUIRE(out[1] == 2); REQUIRE(out[2] == 3);
    REQUIRE(buf.Pull(out, 8) == 2);           // only 4, 5 were left
    REQUIRE(out[0] == 4); REQUIRE(out[1] == 5);
    for (int i = 2; i < 8; i++) REQUIRE(out[i] == 0.0f); // the rest is silence, never stale audio
    REQUIRE(buf.Buffered() == 0);
    REQUIRE(buf.Pull(out, 4) == 0);
    for (int i = 0; i < 4; i++) REQUIRE(out[i] == 0.0f);
}

TEST_CASE("RemoteTxAudioBuffer stays within its bound by dropping the OLDEST audio", "[tci][txaudio]") {
    RemoteTxAudioBuffer buf(100);
    std::vector<float> a(60), b(60);
    for (int i = 0; i < 60; i++) { a[i] = static_cast<float>(i); b[i] = static_cast<float>(100 + i); }
    REQUIRE(buf.Push(a.data(), 60) == 0);
    REQUIRE(buf.Push(b.data(), 60) == 20);    // 120 > 100 -> the 20 oldest go
    REQUIRE(buf.Buffered() == 100);
    float first;
    buf.Pull(&first, 1);
    REQUIRE(first == 20.0f);                  // samples 0..19 were discarded, not the newest
}

TEST_CASE("RemoteTxAudioBuffer keeps only the newest audio when one push exceeds the bound", "[tci][txaudio]") {
    RemoteTxAudioBuffer buf(50);
    std::vector<float> big(200);
    for (int i = 0; i < 200; i++) big[i] = static_cast<float>(i);
    const size_t dropped = buf.Push(big.data(), 200);
    REQUIRE(dropped == 150);
    REQUIRE(buf.Buffered() == 50);
    float first;
    buf.Pull(&first, 1);
    REQUIRE(first == 150.0f);
}

TEST_CASE("RemoteTxAudioBuffer::Clear empties it", "[tci][txaudio]") {
    RemoteTxAudioBuffer buf(100);
    const float in[] = {1, 2, 3};
    buf.Push(in, 3);
    buf.Clear();
    REQUIRE(buf.Buffered() == 0);
    float out[2];
    REQUIRE(buf.Pull(out, 2) == 0);
    REQUIRE(out[0] == 0.0f);
}

TEST_CASE("RemoteTxAudioBuffer preserves order across many small pushes and pulls (compaction)", "[tci][txaudio]") {
    RemoteTxAudioBuffer buf(50'000);
    float next = 0.0f, expected = 0.0f;
    std::mt19937 rng(9);
    for (int iter = 0; iter < 20000; iter++) {
        const size_t pushN = 1 + rng() % 70;
        std::vector<float> chunk(pushN);
        for (auto& v : chunk) v = next++;
        buf.Push(chunk.data(), pushN);
        const size_t pullN = 1 + rng() % 70;
        std::vector<float> out(pullN);
        const size_t real = buf.Pull(out.data(), pullN);
        for (size_t i = 0; i < real; i++) REQUIRE(out[i] == expected++);
    }
}

TEST_CASE("RemoteTxAudioBuffer works between a producer thread and a consumer thread", "[tci][txaudio]") {
    RemoteTxAudioBuffer buf(4800);
    std::atomic<bool> stop{false};
    std::thread producer([&] {
        float n = 1.0f;
        std::vector<float> chunk(64);
        while (!stop.load()) {
            for (auto& v : chunk) v = n++;
            buf.Push(chunk.data(), chunk.size());
            std::this_thread::yield();
        }
    });
    float lastReal = 0.0f;
    bool ordered = true;
    std::vector<float> out(64);
    for (int i = 0; i < 4000; i++) {
        const size_t real = buf.Pull(out.data(), out.size());
        for (size_t k = 0; k < real; k++) { if (out[k] <= lastReal) ordered = false; lastReal = out[k]; }
        for (size_t k = real; k < out.size(); k++) if (out[k] != 0.0f) ordered = false; // padding is always silence
    }
    stop = true;
    producer.join();
    REQUIRE(ordered);
}
