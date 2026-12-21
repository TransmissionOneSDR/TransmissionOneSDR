#pragma once

#include <QMainWindow>

class QCheckBox;
class QCloseEvent;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QShowEvent;
class QTableWidget;
namespace hl2::gui { class TableLookBoard; }
class QTimer;
class ShortwaveSchedule;

namespace hl2::gui {

/// View > Shortwave Station List: the broadcasts in the EiBi schedule, by default only those scheduled on the air right now, filterable by
/// band and by text (station, language, target area, country). It is the published schedule, not a measurement of what is received.
/// Double-click a row, or use the Tune buttons, to tune receiver 1 or 2 to the station in AM.
class ShortwaveWindow : public QMainWindow {
    Q_OBJECT

public:
    ShortwaveWindow(ShortwaveSchedule* schedule, QWidget* parent = nullptr);

    /// Receiver frequencies in kHz, fed from the main window; with "Follow" set the list jumps to that receiver's band and station.
    void SetReceiverFrequenciesKhz(double rx1Khz, double rx2Khz);

signals:
    void TuneRequested(double khz, int receiver);

protected:
    void showEvent(QShowEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    void Rebuild();
    void TuneSelected(int receiver);
    void ApplyFollow();

    ShortwaveSchedule* _schedule = nullptr;
    QComboBox* _bandCombo = nullptr;
    QLineEdit* _filterEdit = nullptr;
    QCheckBox* _onAirCheck = nullptr;
    QComboBox* _followCombo = nullptr;
    double _rx1Khz = 0.0, _rx2Khz = 0.0, _lastFollowedKhz = -1.0;
    QPushButton* _tuneRx1Button = nullptr;
    QPushButton* _tuneRx2Button = nullptr;
    QLabel* _status = nullptr;
    QTableWidget* _table = nullptr;
    hl2::gui::TableLookBoard* _lookBoard = nullptr;
    QTimer* _timer = nullptr;
};

} // namespace hl2::gui
