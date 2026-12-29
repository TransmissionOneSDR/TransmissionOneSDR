#pragma once

#include <QMainWindow>

#include <array>
#include <vector>

class QCheckBox;
class QCloseEvent;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSlider;
class QSpinBox;
class QMenu;

namespace hl2::gui {

class MeterWidget;
class SliceBoard;

/// One slice as the user sees it (the audio side, hl2::wdsp::SliceSettings, is worked out from this).
struct SliceState {
    bool enabled = false;
    double frequencyHz = 0.0;
    int mode = 1;            // an hl2::wdsp::RxMode value (1 = USB)
    int widthHz = 2700;      // the filter width, as RX1's own width box
    int volumePercent = 100; // 0-150
    bool muted = false;      // silent but still on the spectrum; the volume is kept for unmuting
    bool nr = false, nr2 = false, nnr = false;   // noise reduction on this slice alone
};

inline constexpr int kSliceCount = 3;

/// View > Slices: extra receivers listened to at the same time as RX1, all inside the span RX1's radio receiver already delivers (no extra hardware). Each has its own
/// frequency, mode, filter width and volume. The same slices are drawn on RX1's spectrum, where they can be dragged to tune (see SliceOverlay); this window is the
/// place to type exact values and to add or remove them. MainWindow owns the state and the audio: this window only shows it and reports edits.
class SlicesWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit SlicesWindow(QWidget* parent = nullptr);

    /// Shows the current state without sending any edit back (a box the user is typing in is left alone). `maxOffsetHz` and `mainHz` give the "in range" note.
    void SetStates(const std::array<SliceState, kSliceCount>& states, double mainHz, double maxOffsetHz, int selected);
    /// SDRplay only: each slice's noise reduction ticks and its own signal meter, under whichever look is chosen.
    void SetSdrPlayExtras(bool on);
    void SetSignal(int index, double dbm);
    /// The width a mode normally gets (SSB 2.7 kHz, CW 500 Hz, AM 6 kHz, FM 12 kHz...).
    static int DefaultWidthHz(int mode);
    /// The name the mode box gives an hl2::wdsp::RxMode value.
    static QString ModeName(int mode);

signals:
    void StateEdited(int index, const hl2::gui::SliceState& state);
    void AddRequested();
    void MakeMainRequested(int index);
    void CloseRequested(int index);
    void Selected(int index);

protected:
    void closeEvent(QCloseEvent* event) override;
    void showEvent(QShowEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;   // a double-click on a slice's box mutes it

private:
    struct Row {
        QWidget* box = nullptr;
        QCheckBox* on = nullptr;
        QLineEdit* frequency = nullptr;
        QComboBox* mode = nullptr;
        QSpinBox* width = nullptr;
        QSlider* volume = nullptr;
        QCheckBox* mute = nullptr;
        QLabel* status = nullptr;
        QPushButton* swap = nullptr;
    };
    void EmitEdited(int index);
    void Jump(int index);   // hear only this slice (-1: all of them)
    void ShowJump();
    std::array<QPushButton*, kSliceCount> _jump{};
    QPushButton* _jumpAll = nullptr;
    void ApplyLook();
    void AddLookMenu(QMenu& menu);

    struct Extra {
        QCheckBox* nr = nullptr;
        QCheckBox* nr2 = nullptr;
        QCheckBox* nnr = nullptr;
        MeterWidget* meter = nullptr;
    };
    std::array<Extra, kSliceCount> _extra{};
    QWidget* _extras = nullptr;
    std::array<Row, kSliceCount> _rows{};
    std::array<SliceState, kSliceCount> _states{};
    QPushButton* _addButton = nullptr;
    SliceBoard* _board = nullptr;
    std::vector<QWidget*> _classicParts;   // the form that the drawn looks replace
    double _mainHz = 0.0, _maxOffsetHz = 24000.0;
    int _look = 0;                         // 0 Classic, 1 Cards, 2 Band strip, 3 Compact list
    bool _updating = false;
};

} // namespace hl2::gui

Q_DECLARE_METATYPE(hl2::gui::SliceState)
