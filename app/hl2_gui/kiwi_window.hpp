#pragma once

#include "hl2/audio/rx_denoiser.hpp"
#include "hl2/audio/wav_recorder.hpp"
#include "hl2/freedv/freedv_resampler.hpp"
#include "nnr_blend.hpp"
#include "web_decode.hpp"
#include "hl2/kiwi/kiwi_client.hpp"

#include <atomic>
#include <thread>
#include <QElapsedTimer>
#include <QMainWindow>
#include <memory>

class QCheckBox;
class QComboBox;
class QAbstractButton;
class QButtonGroup;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSlider;

namespace hl2::audio {
class WasapiPlayer;
}

namespace hl2::gui {

class Ft4RxController;
class Ft8RxController;
class KiwiSignalMeter;
class KiwiSpectrumView;
class MainWindow;
class VfoDisplayWidget;
class WsprRxController;

// Listening to a KiwiSDR receiver somewhere else on the network. Receive only; nothing here touches the radio.
class KiwiWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit KiwiWindow(MainWindow* mainWindow, QWidget* parent = nullptr);
    ~KiwiWindow() override;

    KiwiWindow(const KiwiWindow&) = delete;
    KiwiWindow& operator=(const KiwiWindow&) = delete;

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void BuildUi();
    void ConnectOrDisconnect();
    void Stop(const QString& why);
    void SetTuning(double mhz, const QString& mode);
    void Retune();
    void SetZoom(int zoom);
    void UpdateView(bool recentre);
    void SetFollowing(bool on);
    void FollowRx1();
    [[nodiscard]] hl2::kiwi::Tuning CurrentTuning() const;
    [[nodiscard]] double StepKhz() const;

    double _mhz = 14.074;
    QString _modeName = "USB";
    double _topKhz = 30000.0;   // the top of this receiver's range
    hl2::kiwi::View _view{8, 14074.0};
    void SaveList() const;

    MainWindow* _mainWindow;   // not owned
    hl2::kiwi::KiwiClient _client;
    std::unique_ptr<hl2::audio::WasapiPlayer> _player;
    std::unique_ptr<hl2::freedv::Resampler> _to48k;   // noise reduction and the player both work at 48 kHz
    hl2::audio::StreamDenoiser _denoiser;
    std::vector<float> _sound, _dry;
    NnrBlend _blend;
    bool _denoiserOn = false;
    int _widthHz = 0;   // the filter width chosen for this mode; 0 is the usual one
    void ShowWidth();
    // Decoding what this receiver hears. Its own decoders and list: nothing here is answered, logged or reported anywhere.
    void SetDecodeMode(WebDecodeMode mode);
    void StartDecoder();   // a fresh one, with nothing part-recorded
    void RetireDecoders();
    // `call` and `locator` put the station on the globe; a locator that is not a grid square is ignored.
    void AddDecode(int64_t slotStartMillis, const QString& mode, double snrDb, double toneHz, const QString& message,
                   const QString& call, const QString& locator);
    // Recording what is heard (after noise reduction, at full level whatever the volume). Written as WAV, then made into an MP3.
    void SetRecording(bool on);
    void SaveAsMp3(const QString& wavPath);   // on a worker thread; the WAV goes only once the MP3 is written
    std::atomic<bool> _mp3Cancel{false};
    std::vector<std::jthread> _mp3Threads;    // joined by the destructor
    std::vector<std::jthread> _retiring;      // old decoders finishing the decode they were in; joined by the destructor
    hl2::audio::WavRecorder _recorder;
    QString _recordPath;
    QPushButton* _record = nullptr;
    QLabel* _recordLabel = nullptr;
    WebDecodeMode _decode = WebDecodeMode::Off;
    std::unique_ptr<Ft8RxController> _ft8;
    std::unique_ptr<Ft4RxController> _ft4;
    std::unique_ptr<WsprRxController> _wspr;
    int64_t _tunedAtMillis = 0;
    double _decodeDialMhz = 0.0;
    QComboBox* _decodeBox = nullptr;
    QListWidget* _decodes = nullptr;
    QWidget* _decodePanel = nullptr;
    QElapsedTimer _listening;

    QListWidget* _list = nullptr;
    QLineEdit* _address = nullptr;
    QLineEdit* _password = nullptr;
    VfoDisplayWidget* _frequency = nullptr;
    QButtonGroup* _modes = nullptr;
    QComboBox* _step = nullptr;
    KiwiSpectrumView* _spectrum = nullptr;
    QLabel* _zoomLabel = nullptr;
    QSlider* _zoom = nullptr;
    QCheckBox* _follow = nullptr;
    QPushButton* _connect = nullptr;
    KiwiSignalMeter* _signal = nullptr;
    QLabel* _status = nullptr;
    QSlider* _volume = nullptr;
    QSlider* _width = nullptr;
    QLabel* _widthLabel = nullptr;
    QComboBox* _nnr = nullptr;
};

} // namespace hl2::gui
