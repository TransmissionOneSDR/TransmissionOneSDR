#include "notch_overlay.hpp"
#include "notch_style.hpp"
#include "spectrum_spot.hpp"

#include <QApplication>
#include <QEvent>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QPainter>
#include <QPushButton>

#include <algorithm>
#include <cmath>

namespace hl2::gui {

namespace {
constexpr int kRulerBandPx = 31;   // the frequency-ruler strip every spectrum renderer reserves at the bottom
}


// Transparent drag handle over one notch band. The middle moves the notch, the outer few pixels resize it (a
// known-good reference implementation does the same). Sits under the notch's x button and above the spectrum, so a narrow notch takes the clicks over
// its own band only - click-to-tune everywhere else is untouched.
class NotchGrip : public QWidget {
public:
    NotchGrip(NotchOverlay* owner, int slot, QWidget* stack) : QWidget(stack), _owner(owner), _slot(slot) {
        setMouseTracking(true);
        // Must be fully see-through: the app-wide stylesheet gives plain QWidgets an opaque dark background, which
        // would hide the notch fill NotchOverlay paints underneath (the "notch color does nothing" bug).
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_NoSystemBackground);
        setAutoFillBackground(false);
        setStyleSheet("background: transparent;");
    }
    void SetSlot(int slot) { _slot = slot; }

protected:
    void paintEvent(QPaintEvent*) override {} // draws nothing; the band itself is painted by NotchOverlay
    int PartAt(int x) const {
        const int edge = std::min(6, width() / 3);
        if (x < edge) return 1;
        if (x >= width() - edge) return 2;
        return 0;
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (_dragging) {
            _owner->GripMove(_slot, e->globalPosition().x() - _pressGlobalX);
            return;
        }
        setCursor(PartAt(static_cast<int>(e->position().x())) == 0 ? Qt::SizeAllCursor : Qt::SizeHorCursor);
    }
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() != Qt::LeftButton) return;
        _dragging = true;
        _pressGlobalX = e->globalPosition().x();
        _owner->GripPress(_slot, PartAt(static_cast<int>(e->position().x())));
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (e->button() != Qt::LeftButton || !_dragging) return;
        _dragging = false;
        _owner->GripRelease(_slot);
    }
    void wheelEvent(QWheelEvent* e) override { e->ignore(); } // let the spectrum's wheel-tuning handle it

private:
    NotchOverlay* _owner;
    int _slot;
    bool _dragging = false;
    double _pressGlobalX = 0.0;
};

NotchOverlay::NotchOverlay(QWidget* stack) : QWidget(stack), _stack(stack) {
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
    setAttribute(Qt::WA_TranslucentBackground);

    _bar = new QWidget(stack);
    auto* layout = new QHBoxLayout(_bar);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(4);

    const char* style =
        "QPushButton { background: rgba(20,20,20,170); color: #ddd; border: 1px solid #666; border-radius: 3px;"
        " padding: 1px 7px; font-size: 11px; font-weight: bold; }"
        "QPushButton:hover { border-color: #ffb040; color: #fff; }"
        "QPushButton:checked { background: rgba(255,140,0,200); color: #fff; border-color: #ffb040; }"
        "QPushButton:disabled { color: #777; border-color: #444; }";

    _mnfButton = new QPushButton("MNF", _bar);
    _mnfButton->setCheckable(true);
    _mnfButton->setStyleSheet(style);
    _mnfButton->setCursor(Qt::PointingHandCursor);
    connect(_mnfButton, &QPushButton::clicked, this, [this](bool checked) { emit MnfToggled(checked); });

    _addButton = new QPushButton("+MNF", _bar);
    _addButton->setStyleSheet(style);
    _addButton->setCursor(Qt::PointingHandCursor);
    connect(_addButton, &QPushButton::clicked, this, [this] { emit AddNotchRequested(); });

    _autoButton = new QPushButton("Auto", _bar);
    _autoButton->setCheckable(true);
    _autoButton->setStyleSheet(style);
    _autoButton->setCursor(Qt::PointingHandCursor);
    connect(_autoButton, &QPushButton::clicked, this, [this](bool checked) { emit AutoWidthToggled(checked); });

    layout->addWidget(_mnfButton);
    layout->addWidget(_addButton);
    layout->addWidget(_autoButton);
    _bar->adjustSize();

    stack->installEventFilter(this);
    Relayout();
    show();
    _bar->show();
    _bar->raise();
}

void NotchOverlay::Relayout() {
    if (_inLayout) return;
    _inLayout = true;
    setGeometry(_stack->rect());
    if (!_barTaken) _bar->move(6, 4);
    raise();
    if (!_barTaken) _bar->raise();
    PositionDeleteButtons();
    _inLayout = false;
}

// The rows and the readout publish what to stay clear of as properties; the handles move with it.
bool NotchOverlay::event(QEvent* event) {
    if (event->type() == QEvent::DynamicPropertyChange && !_inLayout) {
        PositionDeleteButtons();
        update();
    }
    return QWidget::event(event);
}

bool NotchOverlay::eventFilter(QObject* watched, QEvent* event) {
    if (watched == _stack && (event->type() == QEvent::Resize || event->type() == QEvent::Show ||
                              event->type() == QEvent::ChildAdded)) {
        Relayout();
    }
    return QWidget::eventFilter(watched, event);
}

void NotchOverlay::SetFrequencyRange(double minHz, double maxHz) {
    if (minHz == _minHz && maxHz == _maxHz) return;
    _minHz = minHz;
    _maxHz = maxHz;
    PositionDeleteButtons();
    update();
}

void NotchOverlay::SetNotches(const std::vector<Notch>& notches, int selectedIndex) {
    if (_dragSlot >= 0) return; // mid-drag the overlay is the source of truth; MainWindow is updated through NotchEdited
    bool changed = selectedIndex != _selected || notches.size() != _notches.size();
    for (size_t i = 0; !changed && i < notches.size(); i++)
        changed = notches[i].FrequencyHz != _notches[i].FrequencyHz || notches[i].WidthHz != _notches[i].WidthHz;
    if (!changed) return;
    _notches = notches;
    _selected = selectedIndex;
    PositionDeleteButtons();
    update();
}

void NotchOverlay::SetMnfActive(bool active) {
    _mnfButton->setChecked(active);
    if (_mnfActive == active) return;
    _mnfActive = active;
    update();
}

void NotchOverlay::SetControlsEnabled(bool enabled) {
    _mnfButton->setEnabled(enabled);
    _addButton->setEnabled(enabled);
    _autoButton->setEnabled(enabled);
    for (auto* b : _deleteButtons) b->setEnabled(enabled);
}

void NotchOverlay::SetAutoWidth(bool active) { _autoButton->setChecked(active); }

QWidget* NotchOverlay::TakeControlBar() {
    _barTaken = true;
    // In a header row the buttons take the app theme like their neighbours, not the on-spectrum dark chips.
    for (QPushButton* b : {_mnfButton, _addButton, _autoButton}) b->setStyleSheet(QString());
    _bar->setParent(nullptr); // the caller's addWidget() reparents it
    return _bar;
}

void NotchOverlay::paintEvent(QPaintEvent*) {
    if (_maxHz <= _minHz || _notches.empty()) return;
    QPainter p(this);
    const double span = _maxHz - _minHz;
    const int w = width();
    const int top = NotchTopPx(this);   // below the readout and button rows, as the tuning line
    const int h = std::max(0, height() - kRulerBandPx - top);
    if (h == 0) return;
    const NotchStyle style = ReadNotchStyle(_isRx2);
    const QColor notchColor = style.edge;
    const QColor notchFillColor = style.fill;
    const int fillAlpha = style.fillAlpha;
    QFont font = p.font();
    font.setPixelSize(10);
    p.setFont(font);

    for (size_t i = 0; i < _notches.size(); i++) {
        const auto& n = _notches[i];
        const double lo = n.FrequencyHz - n.WidthHz / 2.0;
        const double hi = n.FrequencyHz + n.WidthHz / 2.0;
        if (hi < _minHz || lo > _maxHz) continue;
        const double x0 = (lo - _minHz) / span * w;
        const double x1 = (hi - _minHz) / span * w;
        // Never thinner than 3 px so a narrow notch on a wide span is still visible.
        const double cx = (x0 + x1) / 2.0;
        const double half = std::max(1.5, (x1 - x0) / 2.0);
        const QRectF r(cx - half, top, half * 2.0, h);
        const bool selected = static_cast<int>(i) == _selected;
        // A flat fill (Settings > Display: Notch Fill Color / Fill Opacity) plus edge lines and handles in the edge color. With MNF off the same color is kept but drawn fainter with dashed
        // edges, so the notches read as "inactive" without ignoring the color the user picked.
        QColor fill = notchFillColor;
        QColor edge = notchColor;
        edge.setAlpha(_mnfActive ? 230 : 110);
        fill.setAlpha(_mnfActive ? fillAlpha : fillAlpha / 2);
        if (_mnfActive) p.fillRect(r, kNotchBlank);   // the notched width is blanked out; with MNF off it stays see-through
        p.fillRect(r, fill);
        QPen edgePen(edge, selected ? 2 : 1);
        if (!_mnfActive) edgePen.setStyle(Qt::DashLine);
        p.setPen(edgePen);
        p.drawLine(QPointF(r.left(), top), QPointF(r.left(), top + h));
        p.drawLine(QPointF(r.right(), top), QPointF(r.right(), top + h));
        // Grab handles on both edges (the drag zones): a short, brighter bar mid-height on each side.
        p.fillRect(QRectF(r.left() - 1.5, top + h / 2.0 - 12, 4.0, 24), edge);
        p.fillRect(QRectF(r.right() - 2.5, top + h / 2.0 - 12, 4.0, 24), edge);
        if (selected) {
            p.setPen(edge);
            p.drawText(QPointF(std::min<double>(r.right() + 3, w - 60), top + 24),
                       QString("%1 Hz").arg(static_cast<int>(std::lround(n.WidthHz))));
        }
    }
}

// One small "x" per notch, at the top of its band, that deletes that notch. Created on demand and hidden when
// there are more buttons than visible notches, so the spectrum's frequency-range updates stay cheap.
void NotchOverlay::PositionDeleteButtons() {
    const bool outer = !_inLayout;
    _inLayout = true;
    const double span = _maxHz - _minHz;
    while (_deleteButtons.size() < _notches.size()) {
        auto* b = new QPushButton(QString::fromUtf8("\xC3\x97"), _stack);
        b->setFixedSize(14, 14);
        b->setCursor(Qt::PointingHandCursor);
        b->setStyleSheet("QPushButton { background: rgba(20,20,20,190); color: #fff; border: 1px solid #ff7070;"
                         " border-radius: 2px; padding: 0; font-size: 11px; font-weight: bold; }"
                         "QPushButton:hover { background: rgba(200,40,40,230); }"
                         "QPushButton:disabled { color: #777; border-color: #555; }");
        const int slot = static_cast<int>(_deleteButtons.size());
        connect(b, &QPushButton::clicked, this, [this, slot] { emit DeleteNotchRequested(slot); });
        _deleteButtons.push_back(b);
    }
    // Drag handles first (below the x buttons in z-order), one per notch.
    while (_grips.size() < _notches.size()) {
        auto* g = new NotchGrip(this, static_cast<int>(_grips.size()), _stack);
        _grips.push_back(g);
    }
    for (size_t i = 0; i < _grips.size(); i++) {
        QWidget* g = _grips[i];
        if (i >= _notches.size() || span <= 0.0) {
            g->hide();
            continue;
        }
        const auto& n = _notches[i];
        const double cx = (n.FrequencyHz - _minHz) / span * width();
        const double half = std::max(8.0, n.WidthHz / span * width() / 2.0);
        if (n.FrequencyHz + n.WidthHz / 2.0 < _minHz || n.FrequencyHz - n.WidthHz / 2.0 > _maxHz) {
            g->hide();
            continue;
        }
        const int bandHeight = height() - kRulerBandPx - NotchTopPx(this);
        if (bandHeight <= 0) {   // no room under the buttons: nothing is drawn here, so nothing to grab
            g->hide();
            continue;
        }
        g->setGeometry(static_cast<int>(cx - half), NotchTopPx(this), static_cast<int>(half * 2.0), bandHeight);
        g->show();
        g->raise();
    }
    for (size_t i = 0; i < _deleteButtons.size(); i++) {
        QPushButton* b = _deleteButtons[i];
        if (i >= _notches.size() || span <= 0.0) {
            b->hide();
            continue;
        }
        const double f = _notches[i].FrequencyHz;
        const int bandTop = NotchTopPx(this);
        if (f < _minHz || f > _maxHz || height() - kRulerBandPx - bandTop <= 0) {
            b->hide();
            continue;
        }
        const int x = static_cast<int>((f - _minHz) / span * width());
        b->move(std::clamp(x - 7, 0, std::max(0, width() - 14)), bandTop > 0 ? bandTop + 2 : 30);
        b->show();
        b->raise();
    }
    if (!_barTaken) _bar->raise();
    if (outer) _inLayout = false;
}

void NotchOverlay::GripPress(int slot, int part) {
    if (slot < 0 || slot >= static_cast<int>(_notches.size())) return;
    _dragSlot = slot;
    _dragPart = part;
    _dragStart = _notches[slot];
}

void NotchOverlay::GripMove(int slot, double dxPixels) {
    if (slot != _dragSlot || slot < 0 || slot >= static_cast<int>(_notches.size()) || width() <= 0) return;
    const double dHz = dxPixels / width() * (_maxHz - _minHz);
    Notch n = _dragStart;
    if (_dragPart == 0) {
        n.FrequencyHz = std::clamp(_dragStart.FrequencyHz + dHz, _minHz, _maxHz);
    } else {
        // Each edge is independent: the dragged edge moves, the opposite edge stays where it was (so the centre
        // shifts by half the move). Width stays within 10..5000 Hz.
        constexpr double kMinW = 10.0, kMaxW = 5000.0;
        double left = _dragStart.FrequencyHz - _dragStart.WidthHz / 2.0;
        double right = _dragStart.FrequencyHz + _dragStart.WidthHz / 2.0;
        if (_dragPart == 1) left = std::clamp(left + dHz, right - kMaxW, right - kMinW);
        else right = std::clamp(right + dHz, left + kMinW, left + kMaxW);
        n.FrequencyHz = (left + right) / 2.0;
        n.WidthHz = right - left;
    }
    _notches[slot] = n;
    PositionDeleteButtons();
    update();
    emit NotchEdited(slot, n.FrequencyHz, n.WidthHz, false);
}

void NotchOverlay::GripRelease(int slot) {
    if (slot != _dragSlot || slot < 0 || slot >= static_cast<int>(_notches.size())) {
        _dragSlot = -1;
        return;
    }
    const Notch n = _notches[slot];
    _dragSlot = -1;
    emit NotchEdited(slot, n.FrequencyHz, n.WidthHz, true);
}

} // namespace hl2::gui
