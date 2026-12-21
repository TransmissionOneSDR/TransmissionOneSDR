#pragma once

#include <QImage>
#include <QWidget>
#include <memory>
#include <vector>

#include "camera_capture.hpp"

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QTimer;

// Webcam panel, 2026-10-11 (user: "live video window in its own panel ... use our custom gradients etc so it matches the rest of the app").
// A floating panel (View > Camera) that shows one camera live: pick the camera, press Start, optionally mirror the picture. The camera is
// opened only while the panel is started and visible - hiding the panel (or pressing Stop) releases it. Styled like every other panel
// (RX1's accent, the optional gradient background, the VFO-style card behind the picture).
namespace hl2::gui {

/// The picture area: a rounded card (gradient when that option is on) with the newest frame fitted inside it, or a message when there is none.
class CameraView : public QWidget {
    Q_OBJECT

public:
    explicit CameraView(QWidget* parent = nullptr);
    void SetFrame(const QImage& frame);
    void SetMirrored(bool mirrored);
    void SetMessage(const QString& message);
    QSize sizeHint() const override { return {640, 400}; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QImage _frame;
    bool _mirrored = false;
    QString _message;
};

class CameraWindow : public QWidget {
    Q_OBJECT

public:
    explicit CameraWindow(QWidget* parent = nullptr);
    ~CameraWindow() override;

    // For the Camera HUD.
    [[nodiscard]] bool IsRunning() const { return _capture != nullptr; }
    [[nodiscard]] QImage CurrentFrame() const;   // the newest picture, empty when the camera is off
    [[nodiscard]] bool Mirrored() const;
    [[nodiscard]] QString StatusText() const;
    void ToggleStartStop();
    void ToggleMirror();
    void HudHeartbeat();   // called while the HUD is on screen

protected:
    void closeEvent(QCloseEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void RefreshDevices();
    void StartCamera();
    void StopCamera();
    void PollFrame();

    QComboBox* _deviceCombo = nullptr;
    QPushButton* _refreshButton = nullptr;
    QPushButton* _startButton = nullptr;
    QCheckBox* _mirrorCheck = nullptr;
    QLabel* _statusLabel = nullptr;
    CameraView* _view = nullptr;
    QTimer* _pollTimer = nullptr;
    std::unique_ptr<CameraCapture> _capture;
    qint64 _shownSequence = -1;
    qint64 _hudSeenMs = 0;   // when the HUD last asked
    [[nodiscard]] bool HudWatching() const;
    std::vector<CameraDevice> _devices;
};

} // namespace hl2::gui
