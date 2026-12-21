#pragma once

#include <vector>

#include <QMainWindow>
#include <QStringList>

class QCheckBox;
class QCloseEvent;
class QLabel;
class QPushButton;
class QTableWidget;
namespace hl2::gui { class TableLookBoard; }

namespace hl2::gui {

/// View > CW Skimmer: decodes every CW signal across the receiver's whole 192 kHz passband at once and lists what it reads, newest first
/// (time, frequency, speed, strength, text). Double-click a row to tune RX1 there in CW. It reads the signals the radio is receiving
/// now, so it works on whatever band RX1 is tuned to; a retune starts it afresh.
class CwSkimmerWindow : public QMainWindow {
    Q_OBJECT

public:
    /// One decoded line as the table shows it (what the CW Skimmer HUD lists). `serial` stays with the line while it exists.
    struct Line {
        int serial = 0;
        double frequencyHz = 0.0;
        double wpm = 0.0;
        double snrDb = 0.0;
        QStringList cells;   // UTC, frequency (kHz), WPM, SNR (dB), text
    };

    explicit CwSkimmerWindow(QWidget* parent = nullptr);

    [[nodiscard]] bool SkimmerEnabled() const;
    /// A decoded line; `frequencyHz` is absolute (the receiver's centre plus the signal's offset).
    void AddLine(double frequencyHz, double wpm, double snrDb, const QString& text);
    /// How many signals are being followed right now (shown on the status line).
    void SetActiveSignals(int count);
    /// The lines the table is showing now (so "Only lines with a call sign" applies), newest first.
    [[nodiscard]] std::vector<Line> ShownLines() const;
    /// The frequency of the line with this serial, or 0 when it is gone.
    [[nodiscard]] double LineFrequencyHz(int serial) const;
    [[nodiscard]] bool CallsOnly() const;
    /// "Off", "Listening..." or how many signals are followed.
    [[nodiscard]] QString StatusText() const;
    // The window's own controls, worked as a click would.
    void ToggleSkimmer();
    void ToggleCallsOnly();
    void ClearLines();

signals:
    void EnabledChanged(bool enabled);
    void TuneRequested(double frequencyHz);

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void ApplyFilter();
    void SetStatus(const QString& text);
    QString _statusText;

    QCheckBox* _enableCheck = nullptr;
    QCheckBox* _callsOnlyCheck = nullptr;
    QLabel* _status = nullptr;
    QPushButton* _clearButton = nullptr;
    QTableWidget* _table = nullptr;
    hl2::gui::TableLookBoard* _lookBoard = nullptr;
    int _nextSerial = 0;
};

} // namespace hl2::gui
