#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <vector>

#include "hl2/audio/replay_buffer.hpp"

using namespace hl2::audio;

namespace {
std::vector<float> Ramp(std::size_t n, float from) {
    std::vector<float> v(n);
    for (std::size_t i = 0; i < n; ++i) v[i] = from + 0.0001f * static_cast<float>(i);
    return v;
}
} // namespace

TEST_CASE("ReplayBuffer does nothing until it is enabled", "[audio][replay]") {
    ReplayBuffer buffer(1000, 10);
    buffer.Push(Ramp(500, 0.0f));
    REQUIRE(buffer.Snapshot(5.0).empty());
    REQUIRE(buffer.BufferedSeconds() == 0.0);
}

TEST_CASE("ReplayBuffer returns the most recent audio, oldest first", "[audio][replay]") {
    ReplayBuffer buffer(1000, 10);
    buffer.SetEnabled(true);
    const auto first = Ramp(2000, 0.0f);   // 2 s
    buffer.Push(first);
    REQUIRE(buffer.BufferedSeconds() == 2.0);

    const auto last = buffer.Snapshot(0.5);
    REQUIRE(last.size() == 500);
    for (std::size_t i = 0; i < last.size(); ++i) REQUIRE(std::abs(last[i] - first[1500 + i]) < 1e-3f);

    REQUIRE(buffer.Snapshot(60.0).size() == 2000); // asking for more than is stored gives what there is
}

TEST_CASE("ReplayBuffer forgets the oldest audio once full and stays in order", "[audio][replay]") {
    ReplayBuffer buffer(1000, 2);            // room for 2 s
    buffer.SetEnabled(true);
    std::vector<float> all;
    for (int block = 0; block < 7; ++block) {   // 7 blocks of 0.7 s = 4.9 s through a 2 s buffer
        auto v = Ramp(700, static_cast<float>(block) * 0.1f);
        all.insert(all.end(), v.begin(), v.end());
        buffer.Push(v);
    }
    REQUIRE(buffer.BufferedSeconds() == 2.0);
    const auto snap = buffer.Snapshot(10.0);
    REQUIRE(snap.size() == 2000);
    for (std::size_t i = 0; i < snap.size(); ++i) REQUIRE(std::abs(snap[i] - all[all.size() - 2000 + i]) < 1e-3f);
}

TEST_CASE("ReplayBuffer releases its memory when switched off and clips out-of-range samples", "[audio][replay]") {
    ReplayBuffer buffer(1000, 2);
    buffer.SetEnabled(true);
    buffer.Push(std::vector<float>{2.0f, -3.0f, 0.5f});
    const auto snap = buffer.Snapshot(1.0);
    REQUIRE(snap.size() == 3);
    REQUIRE(snap[0] > 0.99f);
    REQUIRE(snap[1] < -0.99f);
    buffer.SetEnabled(false);
    REQUIRE(buffer.Snapshot(1.0).empty());
    buffer.Push(std::vector<float>{0.1f});
    REQUIRE(buffer.BufferedSeconds() == 0.0);
}

TEST_CASE("WriteWav16 writes a valid mono 16-bit WAV", "[audio][replay]") {
    const auto path = std::filesystem::temp_directory_path() / "hl2_replay_test.wav";
    std::vector<float> samples(480);
    for (std::size_t i = 0; i < samples.size(); ++i) samples[i] = 0.5f * std::sin(0.1f * static_cast<float>(i));
    REQUIRE(WriteWav16(path, samples, 48000));

    std::ifstream file(path, std::ios::binary);
    std::vector<char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    file.close();
    std::filesystem::remove(path);
    REQUIRE(bytes.size() == 44 + samples.size() * 2);
    REQUIRE(std::string(bytes.data(), 4) == "RIFF");
    REQUIRE(std::string(bytes.data() + 8, 4) == "WAVE");
    REQUIRE(std::string(bytes.data() + 36, 4) == "data");
    auto u32 = [&](std::size_t at) {
        return static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[at])) | (static_cast<unsigned char>(bytes[at + 1]) << 8) |
               (static_cast<unsigned char>(bytes[at + 2]) << 16) | (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[at + 3])) << 24);
    };
    REQUIRE(u32(4) == 36 + samples.size() * 2);
    REQUIRE(u32(24) == 48000);
    REQUIRE(u32(40) == samples.size() * 2);
}

TEST_CASE("ReadWav16 round-trips what WriteWav16 wrote", "[audio][replay]") {
    const auto path = std::filesystem::temp_directory_path() / "hl2_replay_readwav_test.wav";
    std::vector<float> samples(480);
    for (std::size_t i = 0; i < samples.size(); ++i) samples[i] = 0.5f * std::sin(0.1f * static_cast<float>(i));
    REQUIRE(WriteWav16(path, samples, 44100));

    const auto audio = ReadWav16(path);
    std::filesystem::remove(path);
    REQUIRE(audio.has_value());
    CHECK(audio->sampleRateHz == 44100);
    REQUIRE(audio->samples.size() == samples.size());
    // 16-bit quantization, not bit-exact - same tolerance the ReplayBuffer tests above use.
    for (std::size_t i = 0; i < samples.size(); ++i) CHECK(std::abs(audio->samples[i] - samples[i]) < 1e-3f);
}

TEST_CASE("ReadWav16 returns nullopt for a nonexistent file", "[audio][replay]") {
    CHECK(!ReadWav16(std::filesystem::temp_directory_path() / "hl2_replay_does_not_exist.wav").has_value());
}

TEST_CASE("ReadWav16 returns nullopt for a file that isn't a WAV at all", "[audio][replay]") {
    const auto path = std::filesystem::temp_directory_path() / "hl2_replay_not_a_wav.wav";
    {
        std::ofstream file(path, std::ios::binary);
        file << "this is not a wav file";
    }
    CHECK(!ReadWav16(path).has_value());
    std::filesystem::remove(path);
}

TEST_CASE("ReadWav16 survives a data chunk that claims far more than the file holds", "[audio][replay]") {
    // A corrupt header or a streamed WAV (size field 0xFFFFFFFF) used to ask for a ~4 GB buffer.
    const auto path = std::filesystem::temp_directory_path() / "hl2_replay_huge_data_chunk.wav";
    std::vector<float> samples(480, 0.25f);
    REQUIRE(WriteWav16(path, samples, 16000));
    {
        std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
        file.seekp(40);   // the data chunk's size field in WriteWav16's fixed layout
        const unsigned char huge[4] = {0xFF, 0xFF, 0xFF, 0xFF};
        file.write(reinterpret_cast<const char*>(huge), 4);
    }
    const auto audio = ReadWav16(path);
    std::filesystem::remove(path);
    REQUIRE(audio.has_value());
    CHECK(audio->samples.size() == samples.size());
}
