#pragma once

#include <QMainWindow>

#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <vector>

#include "hl2/acars/decoder.hpp"

#include "hl2/adsb/decoder.hpp"
#include "hl2/ais/decoder.hpp"
#include "hl2/aprs/decoder.hpp"
#include "hl2/sdrplay/receiver.hpp"
#include "hl2/sensors/decoder.hpp"
#include "hl2/sonde/rs41.hpp"
#include "hl2/vdl2/decoder.hpp"

class QComboBox;
class QDoubleSpinBox;
class QJsonArray;
class QLabel;
class QPushButton;
class QTableWidget;
class QWebEngineView;

namespace hl2::gui {

/// View > Aircraft Map and Ship Map (2026-12-22): ADS-B from 1090 MHz, or AIS from 162 MHz, on an SDRplay receiver, as a list and on a map. Like the DAB window it opens the
/// receiver itself, so the main window's connection to it is dropped on Start and made again on Stop (SetRadioHooks).
class AircraftWindow : public QMainWindow {
    Q_OBJECT
public:
    enum class Kind { Aircraft, Ships, Messages, Sensors, Aprs, Vdl2, Balloons };
    explicit AircraftWindow(Kind kind, QWidget* parent = nullptr);
    ~AircraftWindow() override;

    /// Balloons only: puts `mhz` in the frequency box if it is in the weather balloon band and nothing is running.
    void SuggestBalloonFrequency(double mhz);

    void SetRadioHooks(std::function<bool()> release, std::function<void()> restore) {
        _releaseRadio = std::move(release);
        _restoreRadio = std::move(restore);
    }

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void StartOrStop();
    [[nodiscard]] std::uint32_t TuneHz() const;   // for the windows with a frequency list
    void Stop();
    void GiveRadioBack();
    void Refresh();
    void RefreshShips();
    void RefreshAprs();
    void RefreshBalloons();
    void RefreshMessages();
    void ShowOnMap(const QJsonArray& marks);
    Kind _kind;
    QComboBox* _frequency = nullptr;          // ACARS only
    hl2::acars::Decoder _acars;
    std::unique_ptr<hl2::sensors::Decoder> _sensors;   // Sensors only: it holds a few hundred device decoders
    std::vector<hl2::acars::Message> _new;    // decoded, not yet in the table
    hl2::ais::Decoder _ais;
    std::unique_ptr<hl2::vdl2::Decoder> _vdl2;   // VDL2 only
    hl2::aprs::Decoder _aprs;
    std::vector<hl2::aprs::Packet> _packets;   // APRS, decoded and not yet in the table
    std::map<std::string, hl2::aprs::Position> _stations;   // latest position of each
    QDoubleSpinBox* _balloonMhz = nullptr;   // Balloons only
    std::unique_ptr<hl2::sonde::Rs41Decoder> _sonde;
    std::vector<hl2::sonde::Report> _sondeNew;   // decoded, not yet shown
    struct Balloon {
        hl2::sonde::Report last;
        std::vector<std::pair<double, double>> trail;
        int frames = 0;
    };
    std::map<std::string, Balloon> _balloons;

    QPushButton* _start = nullptr;
    QLabel* _status = nullptr;
    QTableWidget* _table = nullptr;
    QWebEngineView* _map = nullptr;   // null in a build without the web maps
    bool _mapReady = false;
    bool _mapCentred = false;

    std::function<bool()> _releaseRadio;
    std::function<void()> _restoreRadio;
    bool _tookRadio = false;
    bool _takingRadio = false;

    std::mutex _mutex;   // the receiver's thread decodes, the window reads
    hl2::adsb::Decoder _decoder;
    std::unique_ptr<hl2::sdrplay::Receiver> _radio;   // declared last: its thread uses the decoder
};

} // namespace hl2::gui
