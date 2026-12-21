#include "spectrum_rows_overlay.hpp"

#include <algorithm>
#include <cstring>

#include <QAction>
#include <QApplication>
#include <QContextMenuEvent>
#include <QEvent>
#include <QHash>
#include <QLabel>
#include <QLayout>
#include <QMenu>
#include <QMouseEvent>
#include <QToolTip>
#include <QPointer>
#include <QRegion>
#include <QTimer>
#include <QVariant>
#include <QWidget>

namespace hl2::gui {
namespace {

constexpr const char* kName = "spectrumRowsPositioner";
constexpr int kTopPx = 6;   // where the rows start when there is nothing above them
constexpr int kGapPx = 14;   // between the rows: the bands row and the AGC row must not look joined (user, 2026-11-27)

// The area the controls of `widget` cover, in the row's coordinates. A plain QWidget is only a container: its gaps stay free.
void AddControlsRegion(const QWidget* row, const QWidget* widget, QRegion& region) {
    for (const QObject* object : widget->children()) {
        const auto* child = qobject_cast<const QWidget*>(object);
        if (!child || child->isWindow() || !child->isVisibleTo(widget)) continue;
        if (std::strcmp(child->metaObject()->className(), "QWidget") == 0) AddControlsRegion(row, child, region);
        else region += QRect(child->mapTo(row, QPoint(0, 0)), child->size());
    }
}

class RowsPositioner : public QObject {
public:
    RowsPositioner(QWidget* host, QWidget* area, const std::vector<QWidget*>& rows, const std::vector<QWidget*>& above)
        : QObject(host), _host(host), _area(area), _hostMinimumWidth(host->minimumWidth()) {
        setObjectName(kName);
        for (QWidget* row : rows) _rows.emplace_back(row);
        for (QWidget* widget : above) _above.emplace_back(widget);
        host->installEventFilter(this);
        if (area != host) area->installEventFilter(this);
        for (QWidget* widget : above) widget->installEventFilter(this);
        for (QWidget* row : rows) Watch(row);
    }

    // At shutdown the area may already be gone (it is a QPointer).
    void Detach() {
        if (_host) _host->setMinimumWidth(_hostMinimumWidth);
        for (const auto& row : _rows) {
            if (!row) continue;
            row->clearMask();
            row->setProperty("onSpectrum", false);
            row->setStyleSheet(_styles.value(row.data()).toString());   // (also re-reads the property)
        }
        SetLabelKeepClear({});
    }

    void Reposition() {
        if (!_host || !_area || _busy) return;
        _busy = true;
        const QPoint origin = _area == _host ? QPoint(0, 0) : _area->mapTo(_host, QPoint(0, 0));
        int y = origin.y() + kTopPx;
        for (const auto& widget : _above) {
            // The readout's own margin is see-through, so the rows may start a few pixels inside it.
            if (widget && widget->parentWidget() == _host && widget->isVisibleTo(_host)) y = std::max(y, widget->geometry().bottom() - 4);
        }
        int widest = 0;
        QVariantList keepClear;
        for (const auto& row : _rows) {
            if (!row || !row->isVisibleTo(_host)) continue;
            if (row->layout()) row->layout()->activate();
            const QSize wanted = row->sizeHint();
            widest = std::max(widest, row->minimumSizeHint().width());
            const int width = std::min(wanted.width(), _area->width());
            row->setGeometry(origin.x() + std::max(0, (_area->width() - width) / 2), y, width, wanted.height());
            if (row->layout()) row->layout()->activate();
            QRegion region;
            AddControlsRegion(row, row, region);
            if (region.isEmpty()) continue;   // every control in it is hidden (a HUD shows them instead): it takes no room
            row->setMask(region);
            row->raise();
            keepClear << region.boundingRect().translated(row->pos() - origin);
            y += wanted.height() + kGapPx;
        }
        _host->setMinimumWidth(std::max(_hostMinimumWidth, widest > 0 ? widest + 2 * origin.x() : 0));
        SetLabelKeepClear(keepClear);
        _busy = false;
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        switch (event->type()) {
        case QEvent::Resize:
        case QEvent::Move:
        case QEvent::Show:
        case QEvent::ShowToParent:
        case QEvent::HideToParent:
        case QEvent::LayoutRequest:
        case QEvent::ChildAdded:
            // After the change has been dealt with, and once however many events one change makes.
            if (!_pending && !_busy) {
                _pending = true;
                QTimer::singleShot(0, this, [this] {
                    _pending = false;
                    Reposition();
                });
            }
            break;
        default:
            break;
        }
        return QObject::eventFilter(watched, event);
    }

private:
    // The row and the containers inside it: showing or hiding anything in them moves the controls.
    void Watch(QWidget* row) {
        _styles.insert(row, row->styleSheet());
        // Labels and tick boxes sit bare on the trace, with no box behind them (user, 2026-12-16): they and the plain containers around
        // them (".QWidget" is that class only) paint no background. The buttons keep a fill: "onSpectrum" tells the theme which they are.
        row->setProperty("onSpectrum", true);
        row->setStyleSheet(row->styleSheet() + QStringLiteral(".QWidget, QLabel, QCheckBox { background: transparent; }"));
        row->installEventFilter(this);
        for (QWidget* child : row->findChildren<QWidget*>()) {
            if (std::strcmp(child->metaObject()->className(), "QWidget") == 0) child->installEventFilter(this);
        }
    }
    void SetLabelKeepClear(const QVariantList& rects) {
        if (!_area) return;
        for (QObject* object : _area->children()) {
            auto* child = qobject_cast<QWidget*>(object);
            if (!child || child->property("dxLabelKeepClear").toList() == rects) continue;
            child->setProperty("dxLabelKeepClear", rects.isEmpty() ? QVariant() : QVariant(rects));
            child->update();
        }
    }

    QPointer<QWidget> _host;
    QPointer<QWidget> _area;
    std::vector<QPointer<QWidget>> _rows;
    std::vector<QPointer<QWidget>> _above;
    QHash<QWidget*, QVariant> _styles;
    int _hostMinimumWidth;
    bool _busy = false;
    bool _pending = false;
};

class RowsMoveHandle : public QLabel {
public:
    RowsMoveHandle(const QString& text, std::function<QWidget*()> area, std::function<bool()> onSpectrum, std::function<void(bool)> move,
                   QWidget* parent)
        : QLabel(text, parent), _area(std::move(area)), _onSpectrum(std::move(onSpectrum)), _move(std::move(move)) {
        setCursor(Qt::OpenHandCursor);
        setAccessibleName("Move the receiver buttons onto or above the spectrum");
    }

protected:
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton) {
            event->ignore();
            return;
        }
        _from = event->globalPosition().toPoint();
        _pressed = true;
        _dragging = false;
        setCursor(Qt::ClosedHandCursor);
        event->accept();
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if (!_pressed) return;
        const QPoint at = event->globalPosition().toPoint();
        if ((at - _from).manhattanLength() >= QApplication::startDragDistance()) _dragging = true;
        if (!_dragging) return;
        const int place = PlaceAt(at);
        QToolTip::showText(at, place > 0 ? "Let go: onto the spectrum" : place < 0 ? "Let go: above the spectrum" : "Drag onto or above the spectrum", this);
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        if (!_pressed || event->button() != Qt::LeftButton) return;
        _pressed = false;
        setCursor(Qt::OpenHandCursor);
        QToolTip::hideText();
        if (!_dragging) return;   // a plain click moves nothing
        const int place = PlaceAt(event->globalPosition().toPoint());
        if (place != 0) Ask(place > 0);
    }
    void contextMenuEvent(QContextMenuEvent* event) override {
        const bool there = _onSpectrum && _onSpectrum();
        auto* menu = new QMenu();
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->setStyleSheet(window()->styleSheet());
        QAction* action = menu->addAction(there ? "Move these buttons above the spectrum" : "Move these buttons onto the spectrum");
        QObject::connect(action, &QAction::triggered, this, [this, there] { Ask(!there); });
        menu->popup(event->globalPos());
        event->accept();
    }

private:
    // +1: inside the spectrum, -1: above it, 0: anywhere else (nothing moves).
    int PlaceAt(const QPoint& global) const {
        const QWidget* area = _area ? _area() : nullptr;
        if (!area) return 0;
        const QPoint at = area->mapFromGlobal(global);
        if (at.y() < 0) return -1;
        return area->rect().contains(at) ? 1 : 0;
    }
    // Later: moving re-parents this very handle.
    void Ask(bool onSpectrum) {
        QTimer::singleShot(0, this, [this, onSpectrum] {
            if (_move && (!_onSpectrum || _onSpectrum() != onSpectrum)) _move(onSpectrum);
        });
    }

    std::function<QWidget*()> _area;
    std::function<bool()> _onSpectrum;
    std::function<void(bool)> _move;
    QPoint _from;
    bool _pressed = false;
    bool _dragging = false;
};

RowsPositioner* PositionerOf(QWidget* host) {
    for (QObject* child : host->children()) {
        if (child->objectName() == QLatin1String(kName)) return static_cast<RowsPositioner*>(child);
    }
    return nullptr;
}

} // namespace

void PlaceRowsOnSpectrum(QWidget* host, QWidget* area, const std::vector<QWidget*>& rows, const std::vector<QWidget*>& above) {
    if (!host) return;
    ReleaseRowsFromSpectrum(host);
    for (QWidget* row : rows) {
        const bool keepHidden = row->testAttribute(Qt::WA_WState_ExplicitShowHide) && row->isHidden();
        row->setParent(host);
        if (!keepHidden) row->show();
    }
    auto* positioner = new RowsPositioner(host, area ? area : host, rows, above);
    positioner->Reposition();
}

QWidget* MakeRowsMoveHandle(const QString& text, std::function<QWidget*()> area, std::function<bool()> onSpectrum,
                            std::function<void(bool)> move, QWidget* parent) {
    return new RowsMoveHandle(text, std::move(area), std::move(onSpectrum), std::move(move), parent);
}

void ReleaseRowsFromSpectrum(QWidget* host) {
    if (!host) return;
    if (RowsPositioner* positioner = PositionerOf(host)) {
        positioner->Detach();
        delete positioner;
    }
}

} // namespace hl2::gui
