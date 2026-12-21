#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>
#include <thread>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "hl2/stream/convert.hpp"
#include "hl2/stream/flv.hpp"
#include "stream_encoders.hpp"

using namespace hl2::gui;

namespace {
struct ComScope {
    HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~ComScope() {
        if (SUCCEEDED(hr)) CoUninitialize();
    }
};
} // namespace

TEST_CASE("BGRA to NV12 uses BT.709 limited range", "[gui][stream]") {
    const int w = 16, h = 16;
    std::vector<std::uint8_t> bgra(w * h * 4, 255);   // white
    std::vector<std::uint8_t> nv12(w * h * 3 / 2);
    hl2::stream::ConvertBgraToNv12(bgra.data(), w * 4, w, h, nv12.data());
    CHECK(nv12[0] == 235);
    CHECK(nv12[w * h] == 128);
    CHECK(nv12[w * h + 1] == 128);
    std::fill(bgra.begin(), bgra.end(), 0);
    for (size_t i = 3; i < bgra.size(); i += 4) bgra[i] = 255;   // black
    hl2::stream::ConvertBgraToNv12(bgra.data(), w * 4, w, h, nv12.data());
    CHECK(nv12[0] == 16);
    for (size_t i = 0; i < bgra.size(); i += 4) bgra[i + 2] = 255;   // red
    hl2::stream::ConvertBgraToNv12(bgra.data(), w * 4, w, h, nv12.data());
    CHECK(nv12[0] >= 60);
    CHECK(nv12[0] <= 70);
    CHECK(nv12[w * h + 1] > 200);   // V (Cr) high for red
}

TEST_CASE("Mono float to stereo 16-bit clips and duplicates", "[gui][stream]") {
    const std::vector<float> in = {0.0f, 0.5f, -2.0f, 2.0f};
    const auto out = hl2::stream::MonoFloatToStereoS16(in);
    REQUIRE(out.size() == 8);
    CHECK(out[2] == out[3]);
    CHECK(out[4] == -32767);
    CHECK(out[6] == 32767);
}

TEST_CASE("Windows H.264 encoder makes decodable Annex B keyframes", "[gui][stream]") {
    ComScope com;
    std::string error;
    auto encoder = H264Encoder::Create(640, 360, 30, 1500, 2, &error);
    if (!encoder) {
        WARN("No H.264 encoder on this PC: " << error);
        return;
    }
    std::vector<std::uint8_t> nv12(640 * 360 * 3 / 2, 128);
    std::vector<EncodedVideoFrame> frames;
    for (int i = 0; i < 40; ++i) {
        for (size_t p = 0; p < 640 * 360; ++p) nv12[p] = static_cast<std::uint8_t>((p + i * 5) & 0xFF);
        for (auto& f : encoder->Encode(nv12.data(), i * 333333LL, i == 0)) frames.push_back(std::move(f));
    }
    REQUIRE(!frames.empty());
    const auto avcc = hl2::stream::AnnexBToAvcc(frames.front().annexB);
    CHECK(avcc.keyframe);
    CHECK(!avcc.sps.empty());
    CHECK(!avcc.pps.empty());
    CHECK(!avcc.payload.empty());
}

TEST_CASE("Windows AAC encoder makes raw AAC frames", "[gui][stream]") {
    ComScope com;
    std::string error;
    auto encoder = AacEncoder::Create(128, &error);
    if (!encoder) {
        WARN("No AAC encoder on this PC: " << error);
        return;
    }
    std::vector<std::int16_t> pcm(48000 * 2);
    for (size_t i = 0; i < 48000; ++i) pcm[2 * i] = pcm[2 * i + 1] = static_cast<std::int16_t>(8000 * std::sin(0.1 * static_cast<double>(i)));
    size_t frames = 0, bytes = 0;
    for (int chunk = 0; chunk < 4; ++chunk) {
        for (const auto& f : encoder->Encode(pcm.data(), 48000)) {
            ++frames;
            bytes += f.size();
        }
    }
    CHECK(frames > 150);   // about 47 AAC frames per second of audio, less the encoder's priming delay
    CHECK(bytes > 1000);
}

TEST_CASE("Windows H.264 encoder handles 4K and reports its speed", "[gui][stream][4k]") {
    ComScope com;
    std::string error;
    auto encoder = H264Encoder::Create(3840, 2160, 30, 20000, 2, &error);
    if (!encoder) {
        WARN("No 4K H.264 encoder on this PC: " << error);
        return;
    }
    std::vector<std::uint8_t> nv12(3840 * 2160 * 3 / 2, 128);
    std::vector<EncodedVideoFrame> frames;
    const auto start = std::chrono::steady_clock::now();
    const int count = 30;
    for (int i = 0; i < count; ++i) {
        for (size_t p = 0; p < 3840 * 2160; p += 7) nv12[p] = static_cast<std::uint8_t>((p / 7 + i * 13) & 0xFF);
        for (auto& f : encoder->Encode(nv12.data(), i * 333333LL, i == 0)) frames.push_back(std::move(f));
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    WARN("4K encode: " << count / seconds << " pictures per second");
    REQUIRE(!frames.empty());
    CHECK(hl2::stream::AnnexBToAvcc(frames.front().annexB).keyframe);
}

TEST_CASE("4K picture conversion speed", "[gui][stream][4k]") {
    std::vector<std::uint8_t> bgra(static_cast<size_t>(3840) * 2160 * 4, 90);
    std::vector<std::uint8_t> nv12(3840 * 2160 * 3 / 2);
    const auto start = std::chrono::steady_clock::now();
    const int count = 10;
    for (int i = 0; i < count; ++i) hl2::stream::ConvertBgraToNv12(bgra.data(), 3840 * 4, 3840, 2160, nv12.data());
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    WARN("BGRA to NV12 at 4K: " << count / seconds << " pictures per second");
    CHECK(count / seconds > 30.0);
}

TEST_CASE("Windows H.264 encoder every size the Go Live window offers", "[gui][stream]") {
    ComScope com;
    struct Case { int w, h, fps, kbps; };
    for (const Case c : {Case{1280, 720, 30, 4500}, Case{1920, 1080, 30, 8000}, Case{854, 480, 30, 2000}, Case{2560, 1440, 30, 12000},
                         Case{2560, 1440, 30, 20000}, Case{2560, 1440, 60, 18000}, Case{3840, 2160, 30, 20000}, Case{3840, 2160, 60, 35000}}) {
        std::string error;
        auto encoder = H264Encoder::Create(c.w, c.h, c.fps, c.kbps, 2, &error);
        INFO(c.w << "x" << c.h << " @" << c.fps << " " << c.kbps << "k: " << error);
        CHECK(encoder != nullptr);
    }
}

TEST_CASE("Graphics card H.264 encoder (when the PC has one) makes keyframes at 2K60", "[gui][stream][hardware]") {
    ComScope com;
    std::string error;
    auto encoder = H264Encoder::Create(2560, 1440, 60, 10000, 2, &error, true);
    REQUIRE(encoder != nullptr);
    WARN("Encoder used: " << encoder->Name() << (encoder->IsHardware() ? " (graphics card)" : " (software fallback)"));
    std::vector<std::uint8_t> nv12(2560 * 1440 * 3 / 2, 128);
    std::vector<EncodedVideoFrame> frames;
    const auto start = std::chrono::steady_clock::now();
    const int count = 120;
    for (int i = 0; i < count; ++i) {
        for (size_t p = 0; p < 2560 * 1440; p += 5) nv12[p] = static_cast<std::uint8_t>((p / 5 + i * 11) & 0xFF);
        for (auto& f : encoder->Encode(nv12.data(), i * 166667LL, i == 0)) frames.push_back(std::move(f));
    }
    for (int i = 0; i < 50 && frames.size() < static_cast<size_t>(count) / 2; ++i) {   // an asynchronous encoder still has frames in its pipeline
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        for (auto& f : encoder->Encode(nv12.data(), (count + i) * 166667LL, false)) frames.push_back(std::move(f));
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    WARN("2K60 encode: " << count / seconds << " pictures per second, " << frames.size() << " frames out");
    REQUIRE(!frames.empty());
    const auto avcc = hl2::stream::AnnexBToAvcc(frames.front().annexB);
    CHECK(avcc.keyframe);
    CHECK(!avcc.sps.empty());
}

#include <QPainter>

TEST_CASE("Streaming thread stage timings at 2K60", "[gui][stream][bench]") {
    ComScope com;
    const int w = 2560, h = 1440;
    auto timeIt = [](const char* name, int count, auto&& fn) {
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < count; ++i) fn();
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / count;
        WARN(name << ": " << ms << " ms per picture (budget at 60/s: 16.7 ms)");
        return ms;
    };
    QImage picture(2900, 1500, QImage::Format_RGB32);   // a typical layout bounding box, a bit bigger than the stream picture
    picture.fill(QColor(30, 60, 120));
    QImage canvas(w, h, QImage::Format_RGB32);
    std::vector<std::uint8_t> nv12(static_cast<size_t>(w) * h * 3 / 2);
    timeIt("canvas alloc + fill black", 20, [&] {
        QImage c(w, h, QImage::Format_RGB32);
        c.fill(Qt::black);
    });
    timeIt("scale 2900x1500 -> 2560x1325 (painter, bilinear)", 20, [&] {
        QPainter p(&canvas);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(QRect(0, 57, 2560, 1325), picture);
    });
    timeIt("scale 2900x1500 -> 2560x1325 (QImage::scaled smooth)", 20, [&] { auto s = picture.scaled(2560, 1325, Qt::IgnoreAspectRatio, Qt::SmoothTransformation); });
    timeIt("copy same size (painter drawImage)", 20, [&] {
        QImage same(w, h, QImage::Format_RGB32);
        QPainter p(&same);
        p.drawImage(0, 0, canvas);
    });
    timeIt("BGRA -> NV12 (2K, 2 threads)", 40, [&] { hl2::stream::ConvertBgraToNv12(canvas.constBits(), static_cast<int>(canvas.bytesPerLine()), w, h, nv12.data()); });
    auto encoder = H264Encoder::Create(w, h, 60, 10000, 2, nullptr, true);
    if (encoder) {
        timeIt("encoder input (hardware)", 40, [&] { auto f = encoder->Encode(nv12.data(), 0, false); });
    }
}
