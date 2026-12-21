#include "agc_lines_overlay.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include <QEvent>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QStackedWidget>

namespace hl2::gui {

namespace {
constexpr int kRulerStripPx = 31;   // every renderer keeps its trace above this strip at the bottom (as in SpectrumInsightOverlay)
constexpr int kHandleWidth = 104;
constexpr int kHandleHeight = 20;
const QColor kKneeColour(0x39, 0xC5, 0xBB);
const QColor kHangColour(0xC0, 0x7C, 0xE8);
}

int AgcLineY(double db, double minDb, double maxDb, int top, int height) {
    if (maxDb <= minDb || height <= 0) return top;
    const double held = std::clamp(db, minDb, maxDb);
    return top + static_cast<int>(std::lround((maxDb - held) / (maxDb - minDb) * (height - 1)));
}

/// The tag on the knee line: names it, and drags it.
class AgcDragHandle final : public QWidget {
public:
    AgcDragHandle(AgcLinesOverlay* owner, QWidget* parent) : QWidget(parent), _owner(owner) {
        setObjectName("agcDragHandle");
        resize(kHandleWidth, kHandleHeight);
        hide();
    }
    void Describe(const QString& text, bool draggable) {
        if (text == _text && draggable == _draggable) return;
        _text = text;
        _draggable = draggable;
        setCursor(draggable ? Qt::SizeVerCursor : Qt::ArrowCursor);
        setToolTip(draggable ? "<qt>The AGC knee: signals above this line are held at a steady loudness. Drag it up or down to change the AGC Threshold.</qt>"
                             : "<qt>The AGC knee: signals above this line are held at a steady loudness. Auto AGC is setting it, so it cannot be dragged.</qt>");
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(kKneeColour, 1));
        painter.setBrush(QColor(10, 14, 18, 210));
        painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 5, 5);
        QFont font = painter.font();
        font.setPixelSize(12);
        painter.setFont(font);
        painter.setPen(kKneeColour);
        painter.drawText(rect(), Qt::AlignCenter, _text);
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (!_draggable || event->button() != Qt::LeftButton) return;
        _pressY = event->globalPosition().y();
        _dbPerPixel = _owner->DbPerPixel();
        _owner->_dragging = true;
        if (_owner->onDragStart) _owner->onDragStart();
        event->accept();
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if (!_owner->_dragging) return;
        if (_owner->onDrag) _owner->onDrag((_pressY - event->globalPosition().y()) * _dbPerPixel);
        event->accept();
    }
    void mouseReleaseEvent(QMouseEvent* event) override {
        _owner->_dragging = false;
        event->accept();
    }

private:
    AgcLinesOverlay* _owner;
    QString _text;
    bool _draggable = false;
    double _pressY = 0.0;
    double _dbPerPixel = 0.0;
};

AgcLinesOverlay::AgcLinesOverlay(QWidget* stack) : QWidget(stack), _stack(stack) {
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
    setAttribute(Qt::WA_TranslucentBackground);
    setAutoFillBackground(false);
    setStyleSheet("background: transparent;");
    _handle = new AgcDragHandle(this, stack);
    stack->installEventFilter(this);
    setGeometry(stack->rect());
    // Changing renderer brings the new page to the front, over these lines: go back on top of it.
    if (auto* pages = qobject_cast<QStackedWidget*>(stack)) {
        connect(pages, &QStackedWidget::currentChanged, this, [this] { if (!isHidden()) Relayout(); });
    }
    hide();   // shown by Feed when the lines are switched on
}

void AgcLinesOverlay::TraceSpan(int& top, int& height) const {
    top = 0;
    height = std::max(1, this->height() - kRulerStripPx);
}

double AgcLinesOverlay::DbPerPixel() const {
    int top = 0, height = 1;
    TraceSpan(top, height);
    return (_maxDb - _minDb) / std::max(1, height - 1);
}

void AgcLinesOverlay::Relayout() {
    setGeometry(_stack->rect());
    raise();
    PlaceHandle();
}

void AgcLinesOverlay::PlaceHandle() {
    int top = 0, height = 1;
    TraceSpan(top, height);
    const int y = AgcLineY(_state.kneeDb, _minDb, _maxDb, top, height);
    _handle->move(std::max(0, width() - kHandleWidth - 6), std::clamp(y - kHandleHeight / 2, top, std::max(top, top + height - kHandleHeight)));
    _handle->raise();
}

bool AgcLinesOverlay::eventFilter(QObject* watched, QEvent* event) {
    if (watched == _stack && (event->type() == QEvent::Resize || event->type() == QEvent::Show) && isVisible()) Relayout();
    return QWidget::eventFilter(watched, event);
}

void AgcLinesOverlay::hideEvent(QHideEvent* event) {
    _handle->hide();
    _dragging = false;
    QWidget::hideEvent(event);
}

void AgcLinesOverlay::Feed(const AgcLinesState& state, float minDb, float maxDb) {
    if (!state.show) {
        _state = state;
        if (!isHidden()) hide();
        _handle->hide();
        return;
    }
    const bool changed = isHidden() || std::abs(state.kneeDb - _state.kneeDb) > 0.05 || std::abs(state.hangDb - _state.hangDb) > 0.05 ||
                         state.showHang != _state.showHang || state.automatic != _state.automatic || minDb != _minDb || maxDb != _maxDb;
    _state = state;
    _minDb = minDb;
    _maxDb = maxDb;
    if (!changed) return;
    // Which way the line lies when it is off the top or bottom of the trace.
    const QString beyond = state.kneeDb > maxDb ? QString::fromUtf8(" \xE2\x86\x91") : state.kneeDb < minDb ? QString::fromUtf8(" \xE2\x86\x93") : QString();
    _handle->Describe((state.automatic ? QStringLiteral("AGC knee (auto)") : QStringLiteral("AGC knee")) + beyond, !state.automatic);
    if (isHidden()) show();
    Relayout();
    _handle->show();
    update();
}

void AgcLinesOverlay::paintEvent(QPaintEvent*) {
    if (!_state.show) return;
    QPainter painter(this);
    int top = 0, height = 1;
    TraceSpan(top, height);
    const auto line = [&](double db, const QColor& colour) {
        if (db < _minDb || db > _maxDb) return false;
        QColor soft = colour;
        soft.setAlpha(220);
        painter.setPen(QPen(soft, 1, Qt::DashLine));
        const int y = AgcLineY(db, _minDb, _maxDb, top, height);
        painter.drawLine(0, y, width(), y);
        return true;
    };
    line(_state.kneeDb, kKneeColour);
    if (_state.showHang && line(_state.hangDb, kHangColour)) {
        QFont font = painter.font();
        font.setPixelSize(12);
        painter.setFont(font);
        painter.setPen(kHangColour);
        const int y = AgcLineY(_state.hangDb, _minDb, _maxDb, top, height);
        const QString text = QStringLiteral("AGC hang");
        const int textWidth = QFontMetrics(font).horizontalAdvance(text);
        painter.drawText(std::max(0, width() - kHandleWidth - textWidth - 18), std::max(top + 12, y - 3), text);
    }
}

} // namespace hl2::gui
