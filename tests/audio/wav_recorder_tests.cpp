#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

#include <QTemporaryDir>

#include "hl2/audio/replay_buffer.hpp"
#include "hl2/audio/wav_recorder.hpp"

using namespace hl2::audio;

TEST_CASE("WavRecorder writes a playable file in several flushes", "[audio]") {
    QTemporaryDir dir;
    const std::filesystem::path path = std::filesystem::path(dir.filePath("rec.wav").toStdWString());
    WavRecorder rec;
    REQUIRE(rec.Start(path, 8000));
    std::vector<float> block(4000);
    for (std::size_t i = 0; i < block.size(); ++i) block[i] = 0.5f * std::sin(0.1f * static_cast<float>(i));
    rec.Push(block);
    rec.Flush();
    rec.Push(block);
    CHECK(rec.Seconds() == 1.0);
    rec.Stop();
    CHECK_FALSE(rec.Recording());

    auto back = ReadWav16(path);
    REQUIRE(back.has_value());
    CHECK(back->sampleRateHz == 8000);
    REQUIRE(back->samples.size() == 8000);
    CHECK(std::abs(back->samples[100] - block[100]) < 0.001f);
    CHECK(std::abs(back->samples[4100] - block[100]) < 0.001f);
}

TEST_CASE("WavRecorder stops itself at the length limit", "[audio]") {
    QTemporaryDir dir;
    WavRecorder rec;
    REQUIRE(rec.Start(std::filesystem::path(dir.filePath("limit.wav").toStdWString()), 1000, 2.0));
    std::vector<float> block(3000, 0.1f);
    rec.Push(block);
    CHECK_FALSE(rec.Recording());
    CHECK(rec.Seconds() == 2.0);
    rec.Stop();
}
