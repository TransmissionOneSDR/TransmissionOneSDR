#pragma once

#include <QWidget>

#include <vector>

class QEvent;
class QPushButton;

namespace hl2::gui {

/// On-spectrum manual-notch (MNF) overlay, named-profile: the notches drawn as translucent bands across the
/// trace, plus small "MNF" (notches on/off) and "+MNF" (add a notch at the tuned frequency) buttons in the
/// top-left. Parented to the spectrum QStackedWidget so it sits over whichever renderer (QPainter/OpenGL/QRhi) is
/// current, and resizes with it. The painter part is mouse-transparent, so click-to-tune/wheel keep reaching the
/// spectrum; only the two buttons take clicks. Purely a view: MainWindow feeds it the frequency range and notch list
/// every frame and connects the two signals to the existing MNF controls.
class NotchOverlay : public QWidget {
    Q_OBJECT
public:
    struct Notch {
        double FrequencyHz = 0.0;
        double WidthHz = 200.0;
    };

    explicit NotchOverlay(QWidget* stack);

    void SetFrequencyRange(double minHz, double maxHz);
    void SetNotches(const std::vector<Notch>& notches, int selectedIndex);
    void SetMnfActive(bool active);
    void SetControlsEnabled(bool enabled);
    void SetAutoWidth(bool active);

    /// RX2's overlay reads RX2's own notch colors/opacity (Settings > Display), each following RX1's until set.
    void SetIsRx2(bool rx2) { _isRx2 = rx2; update(); }

    /// Hands the MNF / +MNF / Auto button bar to the caller to lay out in a normal layout (the RX header rows)
    /// instead of floating over the spectrum. The buttons keep working and stay in sync; theme styling applies.
    QWidget* TakeControlBar();

signals:
    void MnfToggled(bool active);
    void AddNotchRequested();
    void AutoWidthToggled(bool active);
    void DeleteNotchRequested(int index);
    /// A notch was dragged (moved or resized) on the spectrum; `finished` is true on mouse release.
    void NotchEdited(int index, double frequencyHz, double widthHz, bool finished);

protected:
    void paintEvent(QPaintEvent* event) override;
    bool event(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    friend class NotchGrip;
    void GripPress(int slot, int part);
    void GripMove(int slot, double dxPixels);
    void GripRelease(int slot);
    void Relayout();
    void PositionDeleteButtons();

    QWidget* _stack;
    QWidget* _bar = nullptr; // sibling of this widget, so its buttons stay clickable
    QPushButton* _mnfButton = nullptr;
    QPushButton* _addButton = nullptr;
    QPushButton* _autoButton = nullptr;
    bool _isRx2 = false;
    bool _barTaken = false; // the button bar now lives in a header layout; stop positioning/raising it
    bool _inLayout = false; // guards Relayout/PositionDeleteButtons against the ChildAdded events our own buttons raise
    std::vector<QPushButton*> _deleteButtons; // one small "x" per notch, siblings of this widget like _bar
    std::vector<QWidget*> _grips; // one drag handle per notch: centre = move, edges = resize
    int _dragSlot = -1;
    int _dragPart = 0; // 0 move, 1 left edge, 2 right edge
    Notch _dragStart;
    double _minHz = 0.0;
    double _maxHz = 0.0;
    bool _mnfActive = false;
    int _selected = -1;
    std::vector<Notch> _notches;
};

} // namespace hl2::gui
