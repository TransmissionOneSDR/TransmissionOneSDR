#pragma once

#include <QElapsedTimer>
#include <QMainWindow>
#include <atomic>
#include <memory>
#include <mutex>
#include <vector>

#include "hl2/audio/rx_denoiser.hpp"
#include "nnr_blend.hpp"

class QButtonGroup;
class QComboBox;
class QCheckBox;
class QLabel;
class QPushButton;
class QSlider;
class QTimer;

namespace hl2::audio {
class WasapiPlayer;
}
namespace hl2::sdrplay {
class Receiver;
}

namespace hl2::gui {

class KiwiSignalMeter;
class KiwiSpectrumView;
class MainWindow;
class QRhiWaterfall3DWidget;
class SecondReceiverDsp;
class VfoDisplayWidget;
class Waterfall3DWidget;

// A second receiver beside the radio: an SDRplay RSP with its own tuning, sound, spectrum and waterfall. Receive only, and silent
// while the radio transmits.
class SecondReceiverWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit SecondReceiverWindow(MainWindow* mainWindow, QWidget* parent = nullptr);
    ~SecondReceiverWindow() override;

    SecondReceiverWindow(const SecondReceiverWindow&) = delete;
    SecondReceiverWindow& operator=(const SecondReceiverWindow&) = delete;

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void BuildUi();
    void StartOrStop();
    void Stop(const QString& why);
    void SetTuning(double mhz, const QString& mode);
    void Retune();               // tells the receiver and the demodulator
    void ShowWidth();
    void DrawSpectrum();
    void SetHolographic(bool on);
    void ApplyZoomPan();
    void SetNnr(int index);
    [[nodiscard]] double CentreHz() const;   // where the receiver is tuned: beside the dial for CW
    [[nodiscard]] bool Transmitting() const;

    MainWindow* _mainWindow;   // not owned
    double _mhz = 7.074;
    QString _modeName = "DIGU";
    int _widthHz = 0;          // 0 is the usual width for the mode

    std::unique_ptr<SecondReceiverDsp> _dsp;
    std::unique_ptr<hl2::sdrplay::Receiver> _receiver;
    std::mutex _soundMutex;   // the player and noise reduction, used by the reading thread
    std::unique_ptr<hl2::audio::WasapiPlayer> _player;
    hl2::audio::StreamDenoiser _denoiser;
    NnrBlend _blend;
    std::vector<float> _dry, _audio;
    float _nnrMix = 0.0f;
    bool _denoiserOn = false;

    VfoDisplayWidget* _frequency = nullptr;
    KiwiSpectrumView* _view = nullptr;
    KiwiSignalMeter* _signal = nullptr;
    QButtonGroup* _modes = nullptr;
    QComboBox* _step = nullptr;
    QComboBox* _nnr = nullptr;
    QSlider* _width = nullptr;
    QPushButton* _usual = nullptr;
    QLabel* _widthLabel = nullptr;
    QSlider* _zoom = nullptr;
    QSlider* _pan = nullptr;
    QSlider* _volume = nullptr;
    QSlider* _gain = nullptr;
    QPushButton* _start = nullptr;
    QPushButton* _holographic = nullptr;
    QLabel* _status = nullptr;
    QTimer* _draw = nullptr;
    QElapsedTimer _sinceSpectrum;
    std::atomic<bool> _radioTransmitting{false};
    Waterfall3DWidget* _openGl3d = nullptr;       // made when first asked for; one of these two
    QRhiWaterfall3DWidget* _qrhi3d = nullptr;
    double _floor3d = -1000.0;
};

} // namespace hl2::gui
