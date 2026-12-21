#include "slice_overlay.hpp"

#include <QActionGroup>
#include <QContextMenuEvent>
#include <QEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

#include "hl2/wdsp/wdsp_channel.hpp"

namespace hl2::gui {

namespace {
constexpr int kRulerBandPx = 31;   // the frequency-ruler strip every spectrum renderer reserves at the bottom
}

// Transparent drag handle over one slice's band: a drag tunes the slice, the wheel fine-tunes it, a double-click mutes or unmutes it, a right-click opens its menu.
class SliceGrip : public QWidget {
public:
    SliceGrip(SliceOverlay* owner, int slot, QWidget* stack) : QWidget(stack), _owner(owner), _slot(slot) {
        setMouseTracking(true);
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_NoSystemBackground);
        setAutoFillBackground(false);
        setStyleSheet("background: transparent;");
        setCursor(Qt::SizeHorCursor);
        setContextMenuPolicy(Qt::PreventContextMenu);   // the grip uses the right button itself
    }
    void SetSlot(int slot) { _slot = slot; }

protected:
    void paintEvent(QPaintEvent*) override {}   // the band is painted by SliceOverlay
    void mousePressEvent(QMouseEvent* e) override {
        if (e->button() == Qt::RightButton) {
            _owner->GripMenu(_slot, e->globalPosition().toPoint());
            return;
        }
        if (e->button() != Qt::LeftButton) return;
        _dragging = true;
        _pressGlobalX = e->globalPosition().x();
        _owner->GripPress(_slot);
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if (_dragging) _owner->GripMove(_slot, e->globalPosition().x() - _pressGlobalX);
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        if (e->button() != Qt::LeftButton || !_dragging) return;
        _dragging = false;
        _owner->GripRelease(_slot);
    }
    void mouseDoubleClickEvent(QMouseEvent* e) override {
        if (e->button() == Qt::LeftButton) emit _owner->MuteRequested(SliceIndex());
    }
    void wheelEvent(QWheelEvent* e) override {
        const double notches = e->angleDelta().y() / 120.0;
        const double step = (e->modifiers() & Qt::ControlModifier) ? 10.0 : (e->modifiers() & Qt::ShiftModifier) ? 1000.0 : 100.0;
        emit _owner->SliceNudged(SliceIndex(), notches * step);
        e->accept();
    }

private:
    int SliceIndex() const { return _owner->_items.empty() || _slot < 0 || _slot >= static_cast<int>(_owner->_items.size()) ? -1 : _owner->_items[static_cast<size_t>(_slot)].index; }
    SliceOverlay* _owner;
    int _slot;
    bool _dragging = false;
    double _pressGlobalX = 0.0;
};

QString SliceOverlay::Letter(int index) { return QString(QChar('A' + std::clamp(index, 0, 25))); }

QColor SliceOverlay::ColourFor(int index) {
    static const QColor colours[3] = {QColor(0, 200, 255), QColor(120, 230, 90), QColor(235, 110, 225)};
    return colours[std::clamp(index, 0, 2)];
}

SliceOverlay::SliceOverlay(QWidget* stack) : QWidget(stack), _stack(stack) {
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
    setAttribute(Qt::WA_TranslucentBackground);
    stack->installEventFilter(this);
    Relayout();
    show();
}

void SliceOverlay::UnwatchRenderer(QWidget* renderer) {
    if (!renderer) return;
    renderer->removeEventFilter(this);
    _watched.erase(std::remove(_watched.begin(), _watched.end(), renderer), _watched.end());
}

void SliceOverlay::WatchRenderer(QWidget* renderer) {
    if (!renderer || std::find(_watched.begin(), _watched.end(), renderer) != _watched.end()) return;
    _watched.push_back(renderer);
    renderer->installEventFilter(this);
}

void SliceOverlay::Relayout() {
    if (_inLayout) return;
    _inLayout = true;
    setGeometry(_stack->rect());
    raise();
    PositionGrips();
    _inLayout = false;
}

double SliceOverlay::HzAtX(double x) const {
    if (width() <= 0) return _minHz;
    return _minHz + x / width() * (_maxHz - _minHz);
}

bool SliceOverlay::eventFilter(QObject* watched, QEvent* event) {
    if (watched == _stack && (event->type() == QEvent::Resize || event->type() == QEvent::Show || event->type() == QEvent::ChildAdded)) Relayout();
    // Shift + click on a spectrum renderer places a new slice there instead of tuning RX1 (press and release both taken, so nothing tunes).
    if (std::find(_watched.begin(), _watched.end(), watched) != _watched.end()) {
        const auto type = event->type();
        if (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonRelease || type == QEvent::MouseButtonDblClick) {
            const auto* mouse = static_cast<QMouseEvent*>(event);
            if (mouse->button() == Qt::LeftButton && (mouse->modifiers() & Qt::ShiftModifier) && _maxHz > _minHz && mouse->position().y() < static_cast<QWidget*>(watched)->height() - kRulerBandPx) {
                if (type == QEvent::MouseButtonPress) emit AddSliceRequestedAt(HzAtX(mouse->position().x()));
                return true;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void SliceOverlay::SetFrequencyRange(double minHz, double maxHz) {
    if (minHz == _minHz && maxHz == _maxHz) return;
    _minHz = minHz;
    _maxHz = maxHz;
    PositionGrips();
    update();
}

void SliceOverlay::SetItems(const std::vector<Item>& items, int selectedIndex) {
    if (_dragSlot >= 0) return;   // mid-drag the overlay is the source of truth; MainWindow is told through SliceMoved
    bool changed = selectedIndex != _selected || items.size() != _items.size();
    for (size_t i = 0; !changed && i < items.size(); ++i) {
        changed = items[i].index != _items[i].index || items[i].frequencyHz != _items[i].frequencyHz || items[i].lowHz != _items[i].lowHz || items[i].highHz != _items[i].highHz ||
                  items[i].inSpan != _items[i].inSpan || items[i].muted != _items[i].muted;
    }
    if (!changed) return;
    _items = items;
    _selected = selectedIndex;
    PositionGrips();
    update();
}

void SliceOverlay::PositionGrips() {
    const double span = _maxHz - _minHz;
    while (_grips.size() < _items.size()) _grips.push_back(new SliceGrip(this, static_cast<int>(_grips.size()), _stack));
    for (size_t i = 0; i < _grips.size(); ++i) {
        QWidget* g = _grips[i];
        if (i >= _items.size() || span <= 0.0 || !_items[i].inSpan || _items[i].highHz < _minHz || _items[i].lowHz > _maxHz) {
            g->hide();
            continue;
        }
        const auto& it = _items[i];
        const double x0 = (std::min(it.lowHz, it.highHz) - _minHz) / span * width();
        const double x1 = (std::max(it.lowHz, it.highHz) - _minHz) / span * width();
        const double cx = (x0 + x1) / 2.0;
        const double half = std::max(8.0, (x1 - x0) / 2.0);   // never thinner than a 16 px handle
        g->setGeometry(static_cast<int>(cx - half), 0, static_cast<int>(half * 2.0), std::max(0, height() - kRulerBandPx));
        g->show();
        g->raise();
    }
}

void SliceOverlay::paintEvent(QPaintEvent*) {
    if (_maxHz <= _minHz || _items.empty()) return;
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const double span = _maxHz - _minHz;
    const int w = width();
    const int top = 0;
    const int h = std::max(0, height() - kRulerBandPx);
    QFont font = p.font();
    font.setPixelSize(11);
    font.setBold(true);
    p.setFont(font);

    for (const auto& it : _items) {
        const QColor colour = ColourFor(it.index);
        const bool selected = it.index == _selected;
        const double lo = std::min(it.lowHz, it.highHz);
        const double hi = std::max(it.lowHz, it.highHz);
        if (hi < _minHz || lo > _maxHz) {   // off the visible part: a tab at the edge says which way it is
            const bool left = hi < _minHz;
            const QString text = left ? QString("<  %1").arg(Letter(it.index)) : QString("%1  >").arg(Letter(it.index));
            const QRectF tab(left ? 2.0 : w - 38.0, top + 2.0 + it.index * 18.0, 36.0, 16.0);
            p.fillRect(tab, QColor(0, 0, 0, 150));
            p.setPen(colour);
            p.drawText(tab, Qt::AlignCenter, text);
            continue;
        }
        const double x0 = (lo - _minHz) / span * w;
        const double x1 = (hi - _minHz) / span * w;
        const double cx = (x0 + x1) / 2.0;
        const double half = std::max(2.0, (x1 - x0) / 2.0);
        const QRectF r(cx - half, top, half * 2.0, h);
        QColor fill = colour;
        fill.setAlpha(it.inSpan && !it.muted ? (selected ? 70 : 45) : 18);
        p.fillRect(r, fill);
        QColor edge = colour;
        edge.setAlpha(it.inSpan && !it.muted ? 230 : 110);
        QPen edgePen(edge, selected ? 2 : 1);
        if (!it.inSpan) edgePen.setStyle(Qt::DashLine);
        p.setPen(edgePen);
        p.drawLine(QPointF(r.left(), top), QPointF(r.left(), top + h));
        p.drawLine(QPointF(r.right(), top), QPointF(r.right(), top + h));
        // The slice's own frequency (where its carrier would be) as a line, and a lettered tab on top.
        const double fx = (it.frequencyHz - _minHz) / span * w;
        p.setPen(QPen(edge, 1, Qt::DotLine));
        p.drawLine(QPointF(fx, top), QPointF(fx, top + h));
        const QRectF tab(std::clamp(fx - 10.0, 0.0, w - 20.0), top, 20.0, 16.0);
        p.fillRect(tab, edge);
        p.setPen(QColor(10, 10, 10));
        p.drawText(tab, Qt::AlignCenter, Letter(it.index));
        if (it.muted) {
            p.setPen(edge);
            p.drawText(QRectF(tab.center().x() - 30.0, tab.bottom() + 1.0, 60.0, 14.0), Qt::AlignCenter, "muted");
        }
        if (!it.inSpan) {
            p.setPen(edge);
            p.drawText(QPointF(std::min<double>(r.right() + 4, w - 150), top + 30), "outside what the radio sends: retune RX1 nearer");
        }
    }
}

void SliceOverlay::GripPress(int slot) {
    if (slot < 0 || slot >= static_cast<int>(_items.size())) return;
    _dragSlot = slot;
    _dragStartHz = _items[static_cast<size_t>(slot)].frequencyHz;
    emit SliceSelected(_items[static_cast<size_t>(slot)].index);
}

void SliceOverlay::GripMove(int slot, double dxPixels) {
    if (slot != _dragSlot || slot < 0 || slot >= static_cast<int>(_items.size()) || width() <= 0) return;
    const double dHz = dxPixels / width() * (_maxHz - _minHz);
    Item& it = _items[static_cast<size_t>(slot)];
    const double newHz = _dragStartHz + dHz;
    const double shift = newHz - it.frequencyHz;
    it.frequencyHz = newHz;
    it.lowHz += shift;
    it.highHz += shift;
    PositionGrips();
    update();
    emit SliceMoved(it.index, newHz, false);
}

void SliceOverlay::GripRelease(int slot) {
    if (slot != _dragSlot || slot < 0 || slot >= static_cast<int>(_items.size())) {
        _dragSlot = -1;
        return;
    }
    const Item it = _items[static_cast<size_t>(slot)];
    _dragSlot = -1;
    emit SliceMoved(it.index, it.frequencyHz, true);
}

void SliceOverlay::GripMenu(int slot, const QPoint& globalPos) {
    if (slot < 0 || slot >= static_cast<int>(_items.size())) return;
    const int index = _items[static_cast<size_t>(slot)].index;
    QMenu menu;
    menu.addAction(QString("Slice %1").arg(Letter(index)))->setEnabled(false);
    QAction* mute = menu.addAction("Mute (or double-click)");
    mute->setCheckable(true);
    mute->setChecked(_items[static_cast<size_t>(slot)].muted);
    QAction* swap = menu.addAction("Swap with RX1 (listen to it as the main receiver)");
    QMenu* modes = menu.addMenu("Mode");
    struct ModeChoice { const char* name; hl2::wdsp::RxMode mode; };
    const ModeChoice choices[] = {{"USB", hl2::wdsp::RxMode::Usb}, {"LSB", hl2::wdsp::RxMode::Lsb}, {"CW (upper)", hl2::wdsp::RxMode::CwU}, {"CW (lower)", hl2::wdsp::RxMode::CwL},
                                  {"AM", hl2::wdsp::RxMode::Am}, {"SAM", hl2::wdsp::RxMode::Sam}, {"FM", hl2::wdsp::RxMode::Fm}, {"Digital (upper)", hl2::wdsp::RxMode::DigU},
                                  {"Digital (lower)", hl2::wdsp::RxMode::DigL}};
    std::vector<std::pair<QAction*, int>> modeActions;
    for (const auto& c : choices) modeActions.push_back({modes->addAction(c.name), static_cast<int>(c.mode)});
    menu.addSeparator();
    QAction* close = menu.addAction("Close this slice");
    QAction* chosen = menu.exec(globalPos);
    if (!chosen) return;
    if (chosen == mute) emit MuteRequested(index);
    else if (chosen == swap) emit MakeMainRequested(index);
    else if (chosen == close) emit CloseRequested(index);
    else {
        for (const auto& [action, mode] : modeActions) {
            if (chosen == action) emit ModeRequested(index, mode);
        }
    }
}

} // namespace hl2::gui
