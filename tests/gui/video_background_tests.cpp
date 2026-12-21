#include <catch2/catch_test_macros.hpp>

#include <QCoreApplication>
#include <chrono>
#include <thread>

#include "video_background.hpp"

using hl2::gui::VideoBackground;

TEST_CASE("Video background: file types are recognised by extension", "[gui][video]") {
    CHECK(VideoBackground::IsVideoFile("C:/x/wallpaper.mp4"));
    CHECK(VideoBackground::IsVideoFile("C:/x/WALLPAPER.MP4"));
    CHECK(VideoBackground::IsVideoFile("clip.mov"));
    CHECK_FALSE(VideoBackground::IsVideoFile("picture.png"));
    CHECK_FALSE(VideoBackground::IsVideoFile("picture.jpg"));
    CHECK_FALSE(VideoBackground::IsVideoFile("noextension"));
}

TEST_CASE("Video background: a missing file cannot be opened and the decoder reports failure", "[gui][video]") {
    CHECK_FALSE(VideoBackground::CanOpen("C:/does/not/exist.mp4"));
    auto video = VideoBackground::Acquire("C:/does/not/exist.mp4");
    for (int i = 0; i < 50 && !video->Failed(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(video->Failed());
    CHECK(video->Frame().isNull());
}

// Needs a real video: HL2_VIDEO_SAMPLE=<path to an mp4>. Checks that frames arrive, that they change over time (it is animated, not a still
// frame), and that two receivers asking for the same file share one decoder.
TEST_CASE("Video background: a real mp4 decodes to changing frames [sample]", "[gui][video][sample]") {
    const QByteArray sample = qgetenv("HL2_VIDEO_SAMPLE");
    if (sample.isEmpty()) { SUCCEED("HL2_VIDEO_SAMPLE not set"); return; }
    const QString path = QString::fromLocal8Bit(sample);
    REQUIRE(VideoBackground::CanOpen(path));
    auto video = VideoBackground::Acquire(path);
    auto again = VideoBackground::Acquire(path);
    CHECK(video.get() == again.get());
    for (int i = 0; i < 100 && video->Frame().isNull(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    REQUIRE_FALSE(video->Frame().isNull());
    CHECK(video->Frame().width() <= VideoBackground::kMaxFrameWidth);
    if (qEnvironmentVariableIsSet("HL2_VIDEO_DUMP")) video->Frame().save(qEnvironmentVariable("HL2_VIDEO_DUMP"));   // look at what was decoded
    const QImage first = video->Frame();
    const qint64 firstSequence = video->Sequence();
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    CHECK(video->Sequence() > firstSequence + 10);   // plays at a normal frame rate
    CHECK(video->Frame() != first);                  // and the picture really changes
    CHECK_FALSE(video->Failed());
}

// Timing report for a real file (HL2_VIDEO_SAMPLE): how long until the first frame, the frame rate, and how quickly the decoder stops.
TEST_CASE("Video background: timing of a real mp4 [sample]", "[gui][video][sample][timing]") {
    const QByteArray sample = qgetenv("HL2_VIDEO_SAMPLE");
    if (sample.isEmpty()) { SUCCEED("HL2_VIDEO_SAMPLE not set"); return; }
    using Clock = std::chrono::steady_clock;
    const auto t0 = Clock::now();
    auto video = VideoBackground::Acquire(QString::fromLocal8Bit(sample));
    while (video->Frame().isNull() && Clock::now() - t0 < std::chrono::seconds(30)) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    const double firstMs = std::chrono::duration<double, std::milli>(Clock::now() - t0).count();
    const qint64 seq0 = video->Sequence();
    const auto t1 = Clock::now();
    std::this_thread::sleep_for(std::chrono::seconds(3));
    const double fps = static_cast<double>(video->Sequence() - seq0) / std::chrono::duration<double>(Clock::now() - t1).count();
    const QSize size = video->Frame().size();
    const auto t2 = Clock::now();
    video.reset();   // joins the decoder thread
    const double stopMs = std::chrono::duration<double, std::milli>(Clock::now() - t2).count();
    WARN("first frame after " << firstMs << " ms, " << fps << " fps, shown at " << size.width() << "x" << size.height() << ", stopped in " << stopMs << " ms");
    CHECK(stopMs < 2000.0);
}
