#pragma once

#include <QImage>
#include <QString>
#include <atomic>
#include <memory>
#include <mutex>
#include <thread>

// Live (video) spectrum background, 2026-10-11 (user: "can we also have support for live animated wallpapers in mp4 format").
//
// Decodes a video file with Windows Media Foundation (built into Windows 10/11: no extra library to ship, and H.264 MP4 is decoded by the
// system's own codec) on a worker thread, loops it, and keeps the newest frame for the spectrum to draw. The sound track is ignored. Frames
// are paced to the video's own timestamps. One decoder is shared by every receiver that shows the same file, and it stops when the last one
// lets go of it. Frames wider than kMaxFrameWidth are shrunk as they are decoded, so a 4K wallpaper does not cost 4K of work per frame.
namespace hl2::gui {

class VideoBackground {
public:
    /// True for the file types treated as video (by extension): mp4, m4v, mov, wmv, avi.
    [[nodiscard]] static bool IsVideoFile(const QString& path);

    /// Starts (or joins) the decoder for `path`. Never null; if the file cannot be played, Failed() becomes true shortly afterwards.
    [[nodiscard]] static std::shared_ptr<VideoBackground> Acquire(const QString& path);

    /// Quick check, on the calling thread, that Media Foundation can open the file and find a video stream. Used by the Browse button.
    [[nodiscard]] static bool CanOpen(const QString& path);

    ~VideoBackground();
    VideoBackground(const VideoBackground&) = delete;
    VideoBackground& operator=(const VideoBackground&) = delete;

    /// The newest decoded frame (Format_ARGB32_Premultiplied, fully opaque, top row first); null until the first frame arrives.
    [[nodiscard]] QImage Frame() const;
    /// Increases with every new frame, so a caller can tell whether it has already uploaded the one it holds.
    [[nodiscard]] qint64 Sequence() const { return _sequence.load(std::memory_order_relaxed); }
    [[nodiscard]] bool Failed() const { return _failed.load(std::memory_order_relaxed); }

    static constexpr int kMaxFrameWidth = 960;

private:
    explicit VideoBackground(QString path);
    void Run();

    QString _path;
    std::thread _thread;
    std::atomic<bool> _stop{false};
    std::atomic<bool> _failed{false};
    std::atomic<qint64> _sequence{0};
    mutable std::mutex _mutex;
    QImage _frame;
};

} // namespace hl2::gui
