#pragma once

#include <QMainWindow>
#include <array>
#include <deque>
#include <optional>

#include "hl2/beacon/beacon_listener.hpp"

class QCheckBox;
class QCloseEvent;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QShowEvent;
class QTableWidget;
class QTimer;

namespace hl2::gui {

class BeaconMapWidget;
class TableLookBoard;

/// View > Beacon Monitor: the NCDXF/IARU beacon schedule (which of the 18 worldwide beacons is on 14.100, 18.110, 21.150, 24.930 and
/// 28.200 MHz right now, and next), with a Tune button per frequency and an optional automatic listener that steps RX1 through the
/// frequencies and notes which beacons it hears - a quick picture of which bands are open to where. The listening itself is driven by
/// MainWindow (it owns the receiver); this window shows the schedule and the results.
class BeaconWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit BeaconWindow(QWidget* parent = nullptr);

    void AddResult(const hl2::beacon::BeaconResult& result);
    /// MainWindow calls this when listening starts or stops for a reason other than the box being unticked (disconnect, transmit).
    void SetListening(bool on);
    [[nodiscard]] std::array<bool, 5> EnabledFrequencies() const;
    [[nodiscard]] double MinimumRiseDb() const;
    /// The receiver chosen for tuning and listening: 1 = RX1, 2 = RX2.
    [[nodiscard]] int Receiver() const;
    [[nodiscard]] bool IsListening() const;
    /// Chooses RX1 (1) or RX2 (2) for the Tune buttons and the listener, as the "Use receiver" box does; ignored while the listener is running.
    void SetReceiver(int receiver);
    /// Ticks or unticks "Listen automatically" as a click would (so MainWindow starts or stops the listener); used by the HUD's Listen button.
    void RequestListening(bool on);
    /// The beacon last heard on beacon frequency `frequencyIndex` (0-4) as "4U1UN  (12:04, +9 dB, New York)", or empty.
    [[nodiscard]] QString LastHeardText(int frequencyIndex) const;

    /// The results so far, newest first (the HUD's log reads them).
    [[nodiscard]] const std::deque<hl2::beacon::BeaconResult>& Results() const { return _results; }

signals:
    void ResultAdded(const hl2::beacon::BeaconResult& result);   // the HUD's map and log follow the listener through this
    void TuneRequested(double frequencyHz);
    void ListenToggled(bool on);

protected:
    void showEvent(QShowEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    void RefreshSchedule();
    void RefreshSummary();

    QLabel* _clock = nullptr;
    QTableWidget* _schedule = nullptr;
    QTableWidget* _log = nullptr;
    TableLookBoard* _lookBoard = nullptr;
    QLabel* _summary = nullptr;
    QLabel* _optionsLine = nullptr;
    void RefreshOptionsLine();
    QCheckBox* _listenCheck = nullptr;
    std::array<QCheckBox*, 5> _frequencyChecks{};
    QDoubleSpinBox* _riseSpin = nullptr;
    QComboBox* _receiverCombo = nullptr;
    BeaconMapWidget* _map = nullptr;
    QComboBox* _mapFrequencyCombo = nullptr;
    QTimer* _timer = nullptr;
    std::deque<hl2::beacon::BeaconResult> _results;   // newest first
    std::array<std::optional<hl2::beacon::BeaconResult>, 5> _lastHeard;   // last "heard" result per frequency
};

} // namespace hl2::gui
