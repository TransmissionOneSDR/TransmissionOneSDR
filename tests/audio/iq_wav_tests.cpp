#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <vector>

#include "hl2/audio/iq_wav.hpp"

using hl2::audio::IqPlayer;
using hl2::audio::IqRecorder;

namespace {

std::filesystem::path TempFile(const char* name) { return std::filesystem::temp_directory_path() / name; }

std::vector<float> Tone(std::size_t frames) {
    std::vector<float> iq(frames * 2);
    for (std::size_t n = 0; n < frames; ++n) {
        iq[n * 2] = 0.5f * std::cos(0.05f * static_cast<float>(n));
        iq[n * 2 + 1] = 0.5f * std::sin(0.05f * static_cast<float>(n));
    }
    return iq;
}

} // namespace

TEST_CASE("IQ WAV: a recording plays back as it was recorded", "[iq][audio]") {
    const auto path = TempFile("hl2_iq_roundtrip.wav");
    const std::vector<float> iq = Tone(5000);
    {
        IqRecorder rec;
        REQUIRE(rec.Start(path, 192000));
        rec.Push(iq.data(), 2000);
        rec.Flush();
        rec.Push(iq.data() + 4000, 3000); // the rest, pushed in a second batch
        CHECK(rec.Seconds() == Catch::Approx(5000.0 / 192000.0));
        rec.Stop();
        CHECK_FALSE(rec.Recording());
    }
    CHECK(std::filesystem::file_size(path) == 44 + 5000 * 4);

    IqPlayer player;
    REQUIRE(player.Open(path).empty());
    CHECK(player.SampleRate() == 192000);
    CHECK(player.DurationSeconds() == Catch::Approx(5000.0 / 192000.0));
    std::vector<float> back(2000 * 2);
    REQUIRE(player.Read(back.data(), 2000));
    for (std::size_t i = 0; i < back.size(); ++i) CHECK(back[i] == Catch::Approx(iq[i]).margin(1.0 / 16384));
    REQUIRE(player.Read(back.data(), 2000)); // frames 2000..3999: the second batch continues the first without a gap
    for (std::size_t i = 0; i < back.size(); ++i) CHECK(back[i] == Catch::Approx(iq[4000 + i]).margin(1.0 / 16384));
    player.Close();
    CHECK_FALSE(player.IsOpen());
    CHECK_FALSE(player.Read(back.data(), 10));
    std::filesystem::remove(path);
}

TEST_CASE("IQ WAV: playback wraps round to the start", "[iq][audio]") {
    const auto path = TempFile("hl2_iq_wrap.wav");
    const std::vector<float> iq = Tone(1000);
    IqRecorder rec;
    REQUIRE(rec.Start(path, 192000));
    rec.Push(iq.data(), 1000);
    rec.Stop();

    IqPlayer player;
    REQUIRE(player.Open(path).empty());
    std::vector<float> back(1500 * 2);
    REQUIRE(player.Read(back.data(), 1500)); // 1000 frames, then 500 more from the beginning
    CHECK(back[1000 * 2] == Catch::Approx(iq[0]).margin(1.0 / 16384));
    CHECK(back[1499 * 2 + 1] == Catch::Approx(iq[499 * 2 + 1]).margin(1.0 / 16384));
    player.Close();
    std::filesystem::remove(path);
}

TEST_CASE("IQ WAV: the recording ends itself at its length limit", "[iq][audio]") {
    const auto path = TempFile("hl2_iq_limit.wav");
    const std::vector<float> iq = Tone(1000);
    IqRecorder rec;
    REQUIRE(rec.Start(path, 1000, 1.0)); // 1 second at 1 kHz = 1000 frames
    rec.Push(iq.data(), 600);
    CHECK(rec.Recording());
    rec.Push(iq.data(), 600); // only 400 fit
    CHECK_FALSE(rec.Recording());
    rec.Stop();
    CHECK(std::filesystem::file_size(path) == 44 + 1000 * 4);
    std::filesystem::remove(path);
}

TEST_CASE("IQ WAV: files that are not I/Q recordings are refused", "[iq][audio]") {
    const auto missing = TempFile("hl2_iq_missing_file.wav");
    std::filesystem::remove(missing);
    IqPlayer player;
    CHECK_FALSE(player.Open(missing).empty());

    const auto junk = TempFile("hl2_iq_junk.wav");
    {
        std::ofstream f(junk, std::ios::binary);
        f << "this is not a wav file at all";
    }
    CHECK_FALSE(player.Open(junk).empty());
    CHECK_FALSE(player.IsOpen());
    std::filesystem::remove(junk);

    // A mono 16-bit WAV (an ordinary audio recording) must be refused: an I/Q file has two channels.
    const auto mono = TempFile("hl2_iq_mono.wav");
    {
        std::ofstream f(mono, std::ios::binary);
        const unsigned char head[44] = {'R', 'I', 'F', 'F', 0x24, 0x04, 0, 0, 'W', 'A', 'V', 'E', 'f', 'm', 't', ' ', 16, 0, 0, 0, 1, 0, 1, 0,
                                        0x80, 0xBB, 0, 0, 0x00, 0x77, 0x01, 0, 2, 0, 16, 0, 'd', 'a', 't', 'a', 0x00, 0x04, 0, 0};
        f.write(reinterpret_cast<const char*>(head), 44);
        f << std::string(1024, '\0');
    }
    CHECK(player.Open(mono).find("stereo") != std::string::npos);
    std::filesystem::remove(mono);
}
