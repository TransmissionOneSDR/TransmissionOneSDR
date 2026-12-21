#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <vector>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include "audio_file_decoder.hpp"
#include "hl2/audio/wav_mono16.hpp"

using namespace hl2;

TEST_CASE("Mono 16-bit WAV encode/decode round-trips", "[audio][wav]") {
    std::vector<float> in;
    for (int i = 0; i < 480; ++i) in.push_back(0.5f * std::sin(0.1f * static_cast<float>(i)));
    const auto bytes = audio::EncodeWavMono16(in, 48000);
    REQUIRE(bytes.size() == 44 + in.size() * 2);
    std::vector<float> out;
    int rate = 0;
    REQUIRE(audio::DecodeWavMono16(bytes, out, rate));
    REQUIRE(rate == 48000);
    REQUIRE(out.size() == in.size());
    for (size_t i = 0; i < in.size(); ++i) REQUIRE(std::abs(out[i] - in[i]) < 1e-3f);
    REQUIRE_FALSE(audio::DecodeWavMono16(std::vector<std::uint8_t>(10, 0), out, rate));
}

TEST_CASE("Audio file decoder reads a WAV and converts it to mono 48 kHz", "[audio][wav]") {
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    // One second of a 440 Hz tone at 24 kHz: the decoder must resample it to 48 kHz (about 48000 samples) and keep its level.
    std::vector<float> tone;
    for (int i = 0; i < 24000; ++i) tone.push_back(0.5f * std::sin(2.0f * 3.14159265f * 440.0f * static_cast<float>(i) / 24000.0f));
    const auto bytes = audio::EncodeWavMono16(tone, 24000);
    const QString path = dir.filePath("tone.wav");
    QFile file(path);
    REQUIRE(file.open(QIODevice::WriteOnly));
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<qint64>(bytes.size()));
    file.close();

    std::vector<float> decoded;
    QString error;
    bool truncated = true;
    REQUIRE(gui::DecodeAudioFileToMono48k(path, decoded, error, 3.0, &truncated));
    REQUIRE_FALSE(truncated);
    REQUIRE(decoded.size() > 46000);
    REQUIRE(decoded.size() < 50000);
    float peak = 0.0f;
    for (float v : decoded) peak = std::max(peak, std::abs(v));
    REQUIRE(peak > 0.4f);
    REQUIRE(peak < 0.6f);

    // The limit is honoured.
    REQUIRE(gui::DecodeAudioFileToMono48k(path, decoded, error, 0.25, &truncated));
    REQUIRE(truncated);
    REQUIRE(decoded.size() == 12000);
}

TEST_CASE("Audio file decoder refuses a file that is not audio", "[audio][wav]") {
    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    const QString path = dir.filePath("notaudio.mp3");
    QFile file(path);
    REQUIRE(file.open(QIODevice::WriteOnly));
    file.write("this is plain text, not an MP3");
    file.close();
    std::vector<float> decoded;
    QString error;
    REQUIRE_FALSE(gui::DecodeAudioFileToMono48k(path, decoded, error));
    REQUIRE_FALSE(error.isEmpty());
    REQUIRE(decoded.empty());
}

TEST_CASE("Audio file decoder reads an MP3 when Windows ships one", "[audio][wav]") {
    const QString path = "C:/Windows/ImmersiveControlPanel/SystemSettings/Assets/Aria.mp3";
    if (!QFileInfo::exists(path)) SKIP("no sample MP3 on this PC");
    std::vector<float> decoded;
    QString error;
    bool truncated = false;
    REQUIRE(gui::DecodeAudioFileToMono48k(path, decoded, error, 3.0, &truncated));
    REQUIRE(decoded.size() > 48000); // a spoken sample, longer than a second
    float peak = 0.0f;
    for (float v : decoded) peak = std::max(peak, std::abs(v));
    REQUIRE(peak > 0.05f);
}
