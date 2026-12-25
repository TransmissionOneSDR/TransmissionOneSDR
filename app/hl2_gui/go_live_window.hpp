#pragma once

#include <memory>

#include <QWidget>

#include "app_window_capture.hpp"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QFormLayout;
class QSpinBox;
class QTimer;

namespace hl2::gui {

class LiveStreamer;
class MainWindow;

// Go Live (2026-10-28, user: stream straight to YouTube without OBS, keeping OBS as the other choice): sends the whole application,
// its audio, and optionally the microphone while transmitting, to a YouTube Live (or any RTMP / RTMPS) server. Or saves the same
// stream to a test file so it can be checked before going live. The engine is LiveStreamer; this window is its controls, plus the
// timer that takes the application pictures.
class GoLiveWindow : public QWidget {
    Q_OBJECT

public:
    GoLiveWindow(MainWindow* mainWindow, LiveStreamer& streamer, QWidget* parent = nullptr);
    ~GoLiveWindow() override;

protected:
    void closeEvent(QCloseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    /// No empty strip under the last line: the window takes the height its contents need at this width.
    void showEvent(QShowEvent* event) override;

private:
    void OnGoLiveClicked();
    void OnSavePictureClicked();
    void OnImportFromObsClicked();
    void OnCaptureTick();
    void UpdateStatus();
    void UpdateEnabledState();
    void ApplyDestinationDefaults();

    MainWindow* _mainWindow;
    QFormLayout* _form = nullptr;
    QWidget* _fileRow = nullptr;
    LiveStreamer& _streamer;
    QComboBox* _destinationCombo = nullptr;
    QLineEdit* _serverEdit = nullptr;
    QLineEdit* _keyEdit = nullptr;
    QLineEdit* _filePathEdit = nullptr;
    QPushButton* _browseButton = nullptr;
    QComboBox* _sizeCombo = nullptr;
    QComboBox* _fpsCombo = nullptr;
    QComboBox* _captureMethodCombo = nullptr;
    QComboBox* _encoderCombo = nullptr;
    QSpinBox* _videoKbpsSpin = nullptr;
    QComboBox* _audioKbpsCombo = nullptr;
    QCheckBox* _receiverAudioCheck = nullptr;
    QCheckBox* _micAudioCheck = nullptr;
    QCheckBox* _hidePrivateCheck = nullptr;
    QCheckBox* _openChatCheck = nullptr;
    QLineEdit* _chatEdit = nullptr;
    QPushButton* _goLiveButton = nullptr;
    QPushButton* _savePictureButton = nullptr;
    QPushButton* _importObsButton = nullptr;
    QLabel* _statusLabel = nullptr;
    QTimer* _captureTimer = nullptr;
    QTimer* _statusTimer = nullptr;
    AppWindowCapture _capture;
    std::shared_ptr<AppWindowCapture> _fastCapture;   // used by the streaming thread in the Fast method
    QTimer* _excludedTimer = nullptr;                  // keeps the Fast capture's list of windows to leave out up to date
    double _captureMs = 0.0;     // moving average of how long taking one picture costs the main thread
    qint64 _skipUntilMs = 0;     // pictures are skipped until then, so the capture never takes more than about a third of the main thread
};

} // namespace hl2::gui
