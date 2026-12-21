#pragma once

#include <QImage>
#include <QString>
#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

// Live webcam capture, 2026-10-11 (user: "can a webcam option be made ... live video window in its own panel").
//
// Uses Windows Media Foundation (the same built-in API as the video wallpapers, so there is no extra library to ship): lists the video
// capture devices, and for the chosen one runs a worker thread that keeps the newest frame for the camera panel to draw. The camera is only
// opened while a CameraCapture exists, so its light is off whenever the panel is stopped or hidden. Frames wider than kMaxFrameWidth are
// shrunk as they arrive.
namespace hl2::gui {

struct CameraDevice {
    QString name;           ///< friendly name shown to the operator
    QString symbolicLink;   ///< the stable id used to open it again
};

class CameraCapture {
public:
    /// The video capture devices Windows currently knows about (empty when there is no camera). Cheap enough to call on every Refresh.
    [[nodiscard]] static std::vector<CameraDevice> ListDevices();

    /// Starts capturing from the device with that symbolic link. If it cannot be opened (in use elsewhere, unplugged, or blocked in Windows'
    /// camera privacy settings), Failed() becomes true shortly afterwards.
    explicit CameraCapture(QString symbolicLink);
    ~CameraCapture();
    CameraCapture(const CameraCapture&) = delete;
    CameraCapture& operator=(const CameraCapture&) = delete;

    /// The newest frame (Format_ARGB32_Premultiplied, fully opaque, top row first); null until the first one arrives.
    [[nodiscard]] QImage Frame() const;
    /// Increases with every new frame, so a caller can tell whether it already holds the newest.
    [[nodiscard]] qint64 Sequence() const { return _sequence.load(std::memory_order_relaxed); }
    [[nodiscard]] bool Failed() const { return _failed.load(std::memory_order_relaxed); }

    static constexpr int kMaxFrameWidth = 1280;

private:
    void Run();

    QString _link;
    std::thread _thread;
    std::atomic<bool> _stop{false};
    std::atomic<bool> _failed{false};
    std::atomic<qint64> _sequence{0};
    mutable std::mutex _mutex;
    QImage _frame;
};

} // namespace hl2::gui
