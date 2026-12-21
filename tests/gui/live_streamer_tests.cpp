#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <cmath>
#include <fstream>
#include <thread>
#include <vector>

#include <QPainter>
#include <QTemporaryDir>

#include "live_streamer.hpp"

using namespace hl2::gui;

namespace {

struct FlvTag {
    int type;
    std::uint32_t timestamp;
    std::vector<std::uint8_t> body;
};

std::vector<FlvTag> ReadFlv(const std::filesystem::path& path) {
    std::ifstream f(path, std::ios::binary);
    std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    std::vector<FlvTag> tags;
    if (data.size() < 13 || data[0] != 'F' || data[1] != 'L' || data[2] != 'V') return tags;
    size_t pos = 13;
    while (pos + 11 <= data.size()) {
        const size_t size = (static_cast<size_t>(data[pos + 1]) << 16) | (static_cast<size_t>(data[pos + 2]) << 8) | data[pos + 3];
        const std::uint32_t ts = (static_cast<std::uint32_t>(data[pos + 4]) << 16) | (static_cast<std::uint32_t>(data[pos + 5]) << 8) | data[pos + 6] |
                                 (static_cast<std::uint32_t>(data[pos + 7]) << 24);
        if (pos + 11 + size + 4 > data.size()) break;
        tags.push_back({data[pos], ts, std::vector<std::uint8_t>(data.begin() + static_cast<std::ptrdiff_t>(pos + 11),
                                                                  data.begin() + static_cast<std::ptrdiff_t>(pos + 11 + size))});
        pos += 11 + size + 4;
    }
    return tags;
}

} // namespace

TEST_CASE("LiveStreamer writes a playable FLV test file from pictures and audio", "[gui][stream]") {
    QTemporaryDir dir;
    LiveStreamSettings s;
    s.width = 640;
    s.height = 360;
    s.fps = 15;
    s.videoKbps = 1000;
    s.audioKbps = 128;
    s.filePath = std::filesystem::path(dir.filePath("test.flv").toStdWString());
    LiveStreamer streamer;
    std::string error;
    REQUIRE(streamer.Start(s, &error));

    const auto start = std::chrono::steady_clock::now();
    int frame = 0;
    std::vector<float> tone(480);
    double phase = 0;
    while (std::chrono::steady_clock::now() - start < std::chrono::milliseconds(2500)) {
        QImage image(1000, 600, QImage::Format_RGB32);
        QPainter p(&image);
        p.fillRect(image.rect(), QColor(20 + frame * 5 % 200, 60, 120));
        p.fillRect(QRect(frame * 20 % 900, 100, 80, 80), Qt::white);
        p.end();
        streamer.PushPicture(image);
        for (int block = 0; block < 6; ++block) {   // 6 x 10 ms of a 600 Hz tone per picture, roughly real time
            for (float& v : tone) {
                v = 0.3f * static_cast<float>(std::sin(phase));
                phase += 2.0 * 3.14159265 * 600.0 / 48000.0;
            }
            streamer.PushAudio(LiveAudioSource::Rx1, tone);
        }
        ++frame;
        std::this_thread::sleep_for(std::chrono::milliseconds(66));
    }
    streamer.Stop();
    const LiveStatus status = streamer.Status();
    CHECK(status.state == LiveState::Stopped);

    const auto tags = ReadFlv(s.filePath);
    REQUIRE(tags.size() > 20);
    int script = 0, audio = 0, video = 0;
    bool audioHeader = false, videoHeader = false, keyframe = false;
    std::uint32_t lastVideoTs = 0, lastAudioTs = 0;
    for (const auto& t : tags) {
        if (t.type == 18) ++script;
        if (t.type == 8) {
            ++audio;
            if (t.body.size() >= 2 && t.body[1] == 0) audioHeader = true;
            CHECK(t.timestamp >= lastAudioTs);
            lastAudioTs = t.timestamp;
        }
        if (t.type == 9) {
            ++video;
            if (t.body.size() >= 2 && t.body[1] == 0) videoHeader = true;
            if (t.body.size() >= 2 && t.body[0] == 0x17 && t.body[1] == 1) keyframe = true;
            CHECK(t.timestamp >= lastVideoTs);
            lastVideoTs = t.timestamp;
        }
    }
    CHECK(script == 1);
    CHECK(audioHeader);
    CHECK(videoHeader);
    CHECK(keyframe);
    CHECK(video >= 8);       // 15 pictures a second for 2.5 s, with a wide margin for a loaded PC
    CHECK(audio >= 60);      // about 47 AAC frames per second of the wall clock
    CHECK(lastVideoTs > 1000);
}

TEST_CASE("LiveStreamer rejects bad settings and a missing stream key", "[gui][stream]") {
    LiveStreamer streamer;
    LiveStreamSettings s;
    std::string error;
    s.url = "http://example.com/live";
    s.streamKey = "key";
    CHECK(!streamer.Start(s, &error));
    s.url = "rtmps://a.rtmps.youtube.com:443/live2";
    s.streamKey.clear();
    CHECK(!streamer.Start(s, &error));
    s.streamKey = "key";
    s.width = 641;
    CHECK(!streamer.Start(s, &error));
    CHECK(!streamer.IsRunning());
}

TEST_CASE("LiveStreamer pulls pictures from a source on its own thread", "[gui][stream]") {
    QTemporaryDir dir;
    LiveStreamSettings s;
    s.width = 640;
    s.height = 360;
    s.fps = 15;
    s.videoKbps = 1000;
    s.filePath = std::filesystem::path(dir.filePath("pull.flv").toStdWString());
    std::atomic<int> pulls{0};
    std::atomic<bool> pulledOnMainThread{false};
    const auto mainThread = std::this_thread::get_id();
    LiveStreamer streamer;
    streamer.SetPictureSource([&] {
        if (std::this_thread::get_id() == mainThread) pulledOnMainThread = true;
        QImage image(800, 450, QImage::Format_RGB32);
        image.fill(QColor(30 + pulls * 7 % 200, 80, 140));
        ++pulls;
        return image;
    });
    std::string error;
    REQUIRE(streamer.Start(s, &error));
    std::this_thread::sleep_for(std::chrono::milliseconds(2000));
    streamer.Stop();
    CHECK(!pulledOnMainThread.load());
    CHECK(pulls.load() >= 10);   // about 15 a second, never more than the stream rate
    CHECK(pulls.load() <= 40);
    const auto tags = ReadFlv(s.filePath);
    int video = 0;
    for (const auto& t : tags) video += t.type == 9 ? 1 : 0;
    CHECK(video >= 8);
}
