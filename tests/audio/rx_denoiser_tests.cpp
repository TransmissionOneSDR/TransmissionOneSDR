#include <catch2/catch_test_macros.hpp>

#include "hl2/audio/rx_denoiser.hpp"

#include <cmath>
#include <numeric>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>
#include <timeapi.h>
#include <cstdio>
#include <cstdlib>
#pragma comment(lib, "winmm.lib")

#include <chrono>
#include <filesystem>
#include <random>
#include <thread>

using namespace hl2::audio;

namespace {

// Passes the sound through, so that only the framing shows.
struct Through final : FrameDenoiser {
    std::size_t FrameSize() const override { return 480; }
    void Process(const float* in, float* out) override {
        for (std::size_t i = 0; i < 480; ++i) out[i] = in[i];
    }
};

} // namespace

TEST_CASE("Any block size goes in and comes out one frame later", "[denoise]") {
    StreamDenoiser denoiser;
    denoiser.Use(std::make_unique<Through>());
    std::vector<float> sent, got;
    float next = 1.0f;
    for (const int size : {4096, 1, 479, 481, 512, 7, 2048, 480, 100}) {
        std::vector<float> block(static_cast<std::size_t>(size));
        for (auto& v : block) v = next++;
        sent.insert(sent.end(), block.begin(), block.end());
        denoiser.Process(block, true);
        REQUIRE(block.size() == static_cast<std::size_t>(size));
        got.insert(got.end(), block.begin(), block.end());
    }
    for (std::size_t i = 0; i < got.size(); ++i) REQUIRE(got[i] == (i < 480 ? 0.0f : sent[i - 480]));
}

TEST_CASE("Off, or in a mode that is not voice, the audio is untouched and nothing old comes back", "[denoise]") {
    StreamDenoiser denoiser;
    std::vector<float> block(1000, 0.5f);
    denoiser.Process(block, true);   // no engine
    CHECK(block == std::vector<float>(1000, 0.5f));
    denoiser.Use(std::make_unique<Through>());
    denoiser.Process(block, true);
    std::vector<float> data(1000, 0.25f);
    denoiser.Process(data, false);
    CHECK(data == std::vector<float>(1000, 0.25f));
    std::vector<float> again(1000, 0.125f);
    denoiser.Process(again, true);
    CHECK(again[0] == 0.0f);
    CHECK(again[480] == 0.125f);
}

namespace {

// Hiss on its own, then hiss with a voice-like tone that comes and goes four times a second.
std::vector<float> RunSpectral(float reductionDb, float toneLevel, std::vector<float>* sent = nullptr) {
    StreamDenoiser denoiser;
    denoiser.Use(MakeSpectralDenoiser());
    denoiser.TuneSpectral({reductionDb, 30.0f, 0.0f});
    std::mt19937 rng(7);
    std::normal_distribution<float> hiss(0.0f, 0.02f);
    std::vector<float> got;
    for (int block = 0; block < 400; ++block) {
        std::vector<float> data(480);
        for (int i = 0; i < 480; ++i) {
            const double t = (block * 480 + i) / 48000.0;
            const bool on = std::fmod(t, 0.25) < 0.15;
            data[static_cast<std::size_t>(i)] =
                hiss(rng) + (on ? toneLevel * static_cast<float>(std::sin(2.0 * 3.14159265358979 * 700.0 * t)) : 0.0f);
        }
        if (sent) sent->insert(sent->end(), data.begin(), data.end());
        denoiser.Process(data, true);
        got.insert(got.end(), data.begin(), data.end());
    }
    return got;
}

double Rms(const std::vector<float>& v, std::size_t from) {
    return std::sqrt(SumOfSquares(v.data() + from, v.size() - from) / static_cast<double>(v.size() - from));
}

// How strong the 700 Hz part is, over the second half.
double ToneAt700(const std::vector<float>& v) {
    double s = 0.0, c = 0.0;
    const std::size_t from = v.size() / 2;
    for (std::size_t i = from; i < v.size(); ++i) {
        const double a = 2.0 * 3.14159265358979 * 700.0 * static_cast<double>(i) / 48000.0;
        s += v[i] * std::sin(a);
        c += v[i] * std::cos(a);
    }
    return 2.0 * std::hypot(s, c) / static_cast<double>(v.size() - from);
}

} // namespace

TEST_CASE("NR4 quietens hiss, more when asked for more, and keeps a tone that comes and goes", "[denoise][nr4]") {
    std::vector<float> sent;
    const auto none = RunSpectral(0.0f, 0.0f, &sent);
    const auto some = RunSpectral(10.0f, 0.0f);
    const auto lots = RunSpectral(30.0f, 0.0f);
    const std::size_t half = sent.size() / 2;
    const double cutNone = 20.0 * std::log10(Rms(sent, half) / Rms(none, half));
    const double cutSome = 20.0 * std::log10(Rms(sent, half) / Rms(some, half));
    const double cutLots = 20.0 * std::log10(Rms(sent, half) / Rms(lots, half));
    INFO("hiss cut: " << cutNone << " / " << cutSome << " / " << cutLots << " dB");
    CHECK(std::abs(cutNone) < 1.0);
    CHECK(cutSome > 5.0);
    CHECK(cutLots > cutSome + 3.0);

    std::vector<float> spoken;
    const auto kept = RunSpectral(20.0f, 0.2f, &spoken);
    const double toneDb = 20.0 * std::log10(ToneAt700(kept) / ToneAt700(spoken));
    INFO("tone changed by " << toneDb << " dB");
    CHECK(toneDb > -2.0);
    CHECK(toneDb < 1.0);
}

TEST_CASE("DeepFilterNet quietens plain hiss", "[denoise][deepfilter]") {
    if (!std::filesystem::exists(HL2_DEEPFILTER_DLL)) SKIP("the DeepFilterNet plugin is not here (third_party/deepfilter)");
    auto engine = MakeDeepFilterDenoiser(HL2_DEEPFILTER_DLL);
    REQUIRE(engine != nullptr);
    StreamDenoiser denoiser;
    denoiser.Use(std::move(engine));
    std::mt19937 rng(3);
    std::normal_distribution<float> hiss(0.0f, 0.05f);
    double in = 0.0, out = 0.0;
    for (int block = 0; block < 300; ++block) {
        std::vector<float> audio(480);
        for (auto& v : audio) v = hiss(rng);
        const double before = std::inner_product(audio.begin(), audio.end(), audio.begin(), 0.0);
        denoiser.Process(audio, true);
        std::this_thread::sleep_for(std::chrono::milliseconds(10));   // as fast as the radio would feed it: it works on its own thread
        for (const float v : audio) REQUIRE(std::isfinite(v));
        if (block < 150) continue;
        in += before;
        out += std::inner_product(audio.begin(), audio.end(), audio.begin(), 0.0);
    }
    WARN("DeepFilterNet left " << 10.0 * std::log10(out / in) << " dB of the hiss; meter shows " << denoiser.CutDb() << " dB cut");
    CHECK(out < in * 0.25);
    CHECK(denoiser.CutDb() > 6.0f);
}

TEST_CASE("DeepFilterNet's attenuation limit holds back how much is removed", "[denoise][deepfilter]") {
    if (!std::filesystem::exists(HL2_DEEPFILTER_DLL)) SKIP("the DeepFilterNet plugin is not here (third_party/deepfilter)");
    // How much is left of steady hiss, in dB, with the given limit.
    const auto left = [](float limitDb, float postFilter, bool voiced = false) {
        StreamDenoiser denoiser;
        denoiser.Tune(limitDb, postFilter);   // before the engine: it must still be given it
        auto engine = MakeDeepFilterDenoiser(HL2_DEEPFILTER_DLL);
        REQUIRE(engine);
        denoiser.Use(std::move(engine));
        std::mt19937 rng(5);
        std::normal_distribution<float> hiss(0.0f, 0.05f);
        double in = 0.0, out = 0.0;
        for (int block = 0; block < 400; ++block) {
            std::vector<float> audio(480);
            for (float& s : audio) s = hiss(rng);
            if (voiced) {   // a buzz with harmonics that comes and goes like syllables, under the same hiss
                for (int i = 0; i < 480; ++i) {
                    const double time = (block * 480 + i) / 48000.0;
                    double buzz = 0.0;
                    for (int h = 1; h <= 20; ++h) buzz += std::sin(6.283185307 * 130.0 * h * time) / h;
                    audio[i] += static_cast<float>(0.08 * buzz * std::max(0.0, std::sin(6.283185307 * 3.0 * time)));
                }
            }
            const double before = SumOfSquares(audio.data(), audio.size());
            denoiser.Process(audio, true);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));   // real time: it works on its own thread
            if (block < 200) continue;
            in += before;
            out += SumOfSquares(audio.data(), audio.size());
        }
        return 10.0 * std::log10(out / in);
    };
    const double unlimited = left(100.0f, 0.0f), limited = left(6.0f, 0.0f);
    WARN("hiss left: no limit " << unlimited << " dB, limit 6 dB " << limited << " dB, post filter " << left(100.0f, 0.05f) << " dB");
    const double plain = left(100.0f, 0.0f, true), pushed = left(100.0f, 0.05f, true);
    WARN("voice and hiss left: post filter off " << plain << " dB, on " << pushed << " dB");
    CHECK(pushed < plain);   // a slight effect, but it does reach the engine
    CHECK(limited > unlimited + 6.0);
    CHECK(limited > -12.0);
}

TEST_CASE("DeepFilterNet stays on when fed as the radio feeds it", "[denoise][deepfilter]") {
    if (!std::filesystem::exists(HL2_DEEPFILTER_DLL)) SKIP("the DeepFilterNet plugin is not here (third_party/deepfilter)");
    // 1024 samples every 21 ms, so two or three frames at once. A guard that called 9 ms late stopped it after 18 s.
    auto engine = MakeDeepFilterDenoiser(HL2_DEEPFILTER_DLL);
    REQUIRE(engine);
    std::mt19937 rng(5);
    std::normal_distribution<float> hiss(0.0f, 0.05f);
    std::vector<float> in(480), out(480);
    auto next = std::chrono::steady_clock::now();
    int pending = 0;
    for (int block = 0; block < 30 * 48000 / 1024; ++block) {
        next += std::chrono::microseconds(21333);
        std::this_thread::sleep_until(next);
        for (pending += 1024; pending >= 480; pending -= 480) {
            for (float& v : in) v = hiss(rng);
            engine->Process(in.data(), out.data());
        }
    }
    CHECK_FALSE(engine->GaveUp());
}

TEST_CASE("Ticking DeepFilterNet off and on does not pile up threads", "[denoise][deepfilter]") {
    const auto threads = [] {
        const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        THREADENTRY32 entry{sizeof(entry)};
        int count = 0;
        for (BOOL more = Thread32First(snapshot, &entry); more; more = Thread32Next(snapshot, &entry))
            if (entry.th32OwnerProcessID == GetCurrentProcessId()) ++count;
        CloseHandle(snapshot);
        return count;
    };
    if (!std::filesystem::exists(HL2_DEEPFILTER_DLL)) SKIP("the DeepFilterNet plugin is not here (third_party/deepfilter)");
    REQUIRE(MakeDeepFilterDenoiser(HL2_DEEPFILTER_DLL) != nullptr);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    const int before = threads();
    for (int i = 0; i < 6; ++i) {
        auto engine = MakeDeepFilterDenoiser(HL2_DEEPFILTER_DLL);
        REQUIRE(engine != nullptr);
        std::vector<float> in(engine->FrameSize(), 0.01f), out(engine->FrameSize());
        engine->Process(in.data(), out.data());
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    CHECK(threads() < before + 3);   // other libraries may add one of their own; six new instances would add six
}

TEST_CASE("RNNoise quietens plain hiss", "[denoise]") {
    StreamDenoiser denoiser;
    denoiser.Use(MakeRnNoiseDenoiser());
    std::mt19937 rng(3);
    std::normal_distribution<float> hiss(0.0f, 0.05f);
    double in = 0.0, out = 0.0;
    for (int block = 0; block < 200; ++block) {
        std::vector<float> audio(1024);
        for (auto& v : audio) v = hiss(rng);
        const double before = std::inner_product(audio.begin(), audio.end(), audio.begin(), 0.0);
        denoiser.Process(audio, true);
        for (const float v : audio) REQUIRE(std::isfinite(v));
        if (block < 50) continue;   // while it settles
        in += before;
        out += std::inner_product(audio.begin(), audio.end(), audio.begin(), 0.0);
    }
    CHECK(out < in * 0.25);
}

TEST_CASE("Late frames are counted up to a limit well short of the plugin's own", "[denoise]") {
    LateFrames late;
    for (int i = 0; i < 5000; ++i) late.Note(9.7);   // slow but not late: ordinary when frames arrive together
    for (int i = 0; i < LateFrames::kLimit - 1; ++i) late.Note(15.0);
    CHECK_FALSE(late.TooMany());
    for (int i = 0; i < 1101; ++i) late.Note(3.0);   // ten seconds or so later a quick frame wins one back
    late.Note(15.0);
    CHECK_FALSE(late.TooMany());
    late.Note(15.0);
    CHECK(late.TooMany());
    for (int i = 0; i < 5000; ++i) late.Note(3.0);   // and once given up it stays so
    CHECK(late.TooMany());
}

TEST_CASE("DeepFilterNet survives being fed as fast as it can take it", "[denoise][deepfilter]") {
    if (!std::filesystem::exists(HL2_DEEPFILTER_DLL)) SKIP("the DeepFilterNet plugin is not here (third_party/deepfilter)");
    // With Windows' usual timer this closed the whole program after about a thousand frames.
    auto engine = MakeDeepFilterDenoiser(HL2_DEEPFILTER_DLL);
    REQUIRE(engine);
    std::mt19937 rng(5);
    std::normal_distribution<float> hiss(0.0f, 0.05f);
    std::vector<float> in(480), out(480);
    for (int i = 0; i < 1500; ++i) {
        for (float& v : in) v = hiss(rng);
        engine->Process(in.data(), out.data());
    }
    CHECK_FALSE(engine->GaveUp());
}
