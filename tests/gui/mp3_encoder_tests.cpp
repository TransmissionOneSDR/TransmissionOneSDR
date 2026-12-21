#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <filesystem>
#include <vector>

#include <QTemporaryDir>

#include "hl2/audio/replay_buffer.hpp"
#include "mp3_encoder.hpp"

using namespace hl2::gui;

TEST_CASE("EncodeWavToMp3 turns a WAV into a smaller MP3", "[gui][mp3]") {
    QTemporaryDir dir;
    const std::filesystem::path wav = std::filesystem::path(dir.filePath("in.wav").toStdWString());
    const std::filesystem::path mp3 = std::filesystem::path(dir.filePath("out.mp3").toStdWString());
    std::vector<float> tone(48000 * 3);
    for (std::size_t i = 0; i < tone.size(); ++i) tone[i] = 0.4f * std::sin(0.05f * static_cast<float>(i));
    REQUIRE(hl2::audio::WriteWav16(wav, tone, 48000));

    std::string error;
    const bool ok = EncodeWavToMp3(wav, mp3, 64, &error);
    INFO(error);
    if (!ok && error.find("not available") != std::string::npos) SKIP("This Windows has no MP3 encoder (N edition).");
    REQUIRE(ok);
    REQUIRE(std::filesystem::exists(mp3));
    CHECK(std::filesystem::file_size(mp3) > 5000);
    CHECK(std::filesystem::file_size(mp3) < std::filesystem::file_size(wav) / 4);

    std::string notWavError;
    CHECK_FALSE(EncodeWavToMp3(mp3, std::filesystem::path(dir.filePath("again.mp3").toStdWString()), 64, &notWavError));
    CHECK_FALSE(notWavError.empty());
}

TEST_CASE("EncodeWavToMp3 stops when cancelled and leaves no MP3 behind", "[gui][mp3]") {
    QTemporaryDir dir;
    const std::filesystem::path wav = std::filesystem::path(dir.filePath("in.wav").toStdWString());
    const std::filesystem::path mp3 = std::filesystem::path(dir.filePath("out.mp3").toStdWString());
    std::vector<float> tone(48000 * 2, 0.2f);
    REQUIRE(hl2::audio::WriteWav16(wav, tone, 48000));

    std::atomic<bool> cancel{true};
    std::string error;
    const bool ok = EncodeWavToMp3(wav, mp3, 64, &error, &cancel);
    if (!ok && error.find("not available") != std::string::npos) SKIP("This Windows has no MP3 encoder (N edition).");
    CHECK_FALSE(ok);
    CHECK(error.find("Cancelled") != std::string::npos);
    CHECK_FALSE(std::filesystem::exists(mp3));
}

TEST_CASE("EncodeWavToMp3 with kbps 0 picks the best bitrate the encoder accepts", "[gui][mp3]") {
    QTemporaryDir dir;
    const std::filesystem::path wav = std::filesystem::path(dir.filePath("in.wav").toStdWString());
    const std::filesystem::path mp3 = std::filesystem::path(dir.filePath("best.mp3").toStdWString());
    std::vector<float> tone(48000 * 3);
    for (std::size_t i = 0; i < tone.size(); ++i) tone[i] = 0.4f * std::sin(0.05f * static_cast<float>(i));
    REQUIRE(hl2::audio::WriteWav16(wav, tone, 48000));

    std::string error;
    int used = 0;
    const bool ok = EncodeWavToMp3(wav, mp3, 0, &error, nullptr, &used);
    if (!ok && error.find("not available") != std::string::npos) SKIP("This Windows has no MP3 encoder (N edition).");
    INFO(error);
    REQUIRE(ok);
    INFO("used kbps: " << used);
    CHECK(used >= 64);   // never worse than the old fixed setting
    CHECK(std::filesystem::file_size(mp3) > 5000);
    WARN("Best mono bitrate this encoder accepted: " << used << " kbps");
}
