#pragma once

#include <QString>
#include <QWidget>

#include <vector>

class QEvent;

namespace hl2::gui {

/// The slices (extra receivers listened to at the same time as RX1) drawn on RX1's spectrum: each is a coloured band over its passband with a lettered tab, and can be
/// dragged to tune it. Parented to the spectrum QStackedWidget like NotchOverlay, so it sits over whichever renderer is current; the painted part is mouse-transparent and
/// only a slice's own band takes clicks (a drag grip per slice), so click-to-tune everywhere else is untouched. A Shift + click on the spectrum asks for a new slice there.
/// Purely a view: MainWindow feeds it the frequency range and the slices every frame and acts on the signals.
class SliceOverlay : public QWidget {
    Q_OBJECT
public:
    struct Item {
        int index = 0;
        double frequencyHz = 0.0;   // the slice's own frequency (where the carrier would be)
        double lowHz = 0.0;         // its passband, absolute
        double highHz = 0.0;
        bool inSpan = true;         // false: RX1 is tuned too far away for the radio to deliver it (drawn faded, silent)
        bool muted = false;
    };

    explicit SliceOverlay(QWidget* stack);

    void SetFrequencyRange(double minHz, double maxHz);
    void SetItems(const std::vector<Item>& items, int selectedIndex);
    /// A spectrum renderer to watch for Shift + click (a new slice there). Renderers made later are added here too.
    void WatchRenderer(QWidget* renderer);
    /// Forgets a renderer that is about to be destroyed.
    void UnwatchRenderer(QWidget* renderer);
    /// "A", "B", "C": the tab letter and colour of slice `index`.
    static QString Letter(int index);
    static QColor ColourFor(int index);

signals:
    void SliceMoved(int index, double frequencyHz, bool finished);   // dragged on the spectrum; finished on mouse release
    void SliceNudged(int index, double deltaHz);                     // mouse wheel over its band
    void SliceSelected(int index);
    void MakeMainRequested(int index);                               // from the right-click menu: swap it with RX1
    void MuteRequested(int index);                                   // double-click or the menu: mute or unmute
    void CloseRequested(int index);
    void ModeRequested(int index, int mode);                         // from the right-click menu (an RxMode value)
    void AddSliceRequestedAt(double frequencyHz);                    // Shift + click on the spectrum

protected:
    void paintEvent(QPaintEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    friend class SliceGrip;
    void Relayout();
    void PositionGrips();
    void GripPress(int slot);
    void GripMove(int slot, double dxPixels);
    void GripRelease(int slot);
    void GripMenu(int slot, const QPoint& globalPos);
    [[nodiscard]] double HzAtX(double x) const;

    QWidget* _stack;
    std::vector<QWidget*> _grips;   // one transparent drag handle per slice, children of the stack like the notch grips
    std::vector<Item> _items;
    std::vector<QWidget*> _watched;
    int _selected = -1;
    int _dragSlot = -1;
    double _dragStartHz = 0.0;
    bool _inLayout = false;
    double _minHz = 0.0;
    double _maxHz = 0.0;
};

} // namespace hl2::gui
