#pragma once

#include <string>

#include "dab_eq.hpp"
#include "dab_view.hpp"

#include <QImage>
#include <QMainWindow>
#include <QStringList>

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <mutex>

#include "hl2/audio/band_level_meter.hpp"
#include "hl2/audio/wasapi_player.hpp"
#include "hl2/dab/dab_receiver.hpp"
#include "hl2/sdrplay/receiver.hpp"

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QPushButton;
class QSlider;

namespace hl2::gui {


/// View > DAB Radio (2026-12-22): DAB / DAB+ on an SDRplay receiver. It opens the receiver itself, so the main window's connection to
/// it is dropped on Start and made again on Stop (SetRadioHooks).
class DabWindow : public QMainWindow {
    Q_OBJECT
public:
    /// What the board shows, here and on the HUD.
    [[nodiscard]] DabBoardData BoardData();
    void ChooseStation(int id);
    void SetEqGains(const std::array<int, DabEq::kBands>& db);
    [[nodiscard]] std::vector<double> BandLevels();
    void StartStop() { StartOrStop(); }
    explicit DabWindow(QWidget* parent = nullptr);
    ~DabWindow() override;

    /// `release` disconnects the main window if it holds the SDRplay and says whether it did; `restore` connects it again.
    void SetRadioHooks(std::function<bool()> release, std::function<void()> restore) {
        _releaseRadio = std::move(release);
        _restoreRadio = std::move(restore);
    }
    /// Told the channel's frequency while DAB plays, and 0 when it stops.
    void SetFrequencyHook(std::function<void(double)> show) { _showFrequency = std::move(show); }

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void StartOrStop();
    void Stop();
    void GiveRadioBack();
    void ForgetStation();                       // nothing is playing any more
    void Refresh();
    void Tune(int channelIndex);                // restart on that channel, keeping the main window's radio
    void ToggleScan();
    void ScanStep();
    void Play(const QListWidgetItem& item);     // a station in the list, on whatever channel it is
    void AddStation(const QString& name, const QByteArray& service, double mhz);
    void SaveStations() const;
    void Play(const std::int16_t* samples, std::size_t count, int rateHz);

    QPushButton* _scan = nullptr;
    int _scanIndex = -1;   // the channel being scanned; -1 = not scanning
    int _scanTicks = 0;    // half seconds spent on it
    QByteArray _wanted;    // station to select once its channel has been found
    QComboBox* _channel = nullptr;
    QPushButton* _start = nullptr;
    QListWidget* _services = nullptr;
    QLabel* _status = nullptr;
    DabBoard* _board = nullptr;
    QLineEdit* _find = nullptr;
    QString _playing;             // the station being heard, as listed
    QString _lastText;
    QStringList _earlier;         // its earlier programme texts, newest first
    const void* _pictureShown = nullptr;
    QImage _picture;
    DabEq _eq;                    // guarded by _playerMutex
    std::unique_ptr<hl2::audio::BandLevelMeter> _meter;   // guarded by _playerMutex: the equaliser's animation
    int _meterRate = 0;
    std::atomic<int> _levelsAsked{0};
    std::atomic<float> _peak{0.0f};   // the loudest sample from the receiver since the last look
    int _attenuationDb = 0;           // DAB's own gain control
    std::vector<float> _levels;   // guarded by _playerMutex: recent loudness for the "Big picture" look
    DabNowPlaying _now;
    void UpdateNow();
    QSlider* _volume = nullptr;

    std::mutex _playerMutex;   // the decoder thread plays, the window changes the volume
    std::unique_ptr<hl2::audio::WasapiPlayer> _player;
    std::string _outputDevice;   // read at Start, while the decoder is stopped
    int _playerRate = 0;
    float _gain = 0.5f;
    std::function<bool()> _releaseRadio;
    std::function<void(double)> _showFrequency;
    std::function<void()> _restoreRadio;
    bool _tookRadio = false;   // the main window was connected when DAB started
    bool _takingRadio = false;
    std::unique_ptr<hl2::dab::Receiver> _dab;
    std::unique_ptr<hl2::sdrplay::Receiver> _radio;   // declared last: its thread pushes into _dab
};

} // namespace hl2::gui
