#include "spectrum_insight_overlay.hpp"

#include <QApplication>
#include <QElapsedTimer>
#include <QEvent>
#include <QFontMetrics>
#include <QPainter>
#include <QPolygonF>
#include <QStackedWidget>

#include <algorithm>
#include <cmath>
#include <iterator>

#include "spectrum_spot.hpp"
#include "spectrum_widget.hpp"
#include "theme.hpp"

namespace hl2::gui {

namespace {
constexpr int kRulerStripPx = 31; // SpectrumWidget::kRulerHeight: every renderer keeps its trace above this strip at the bottom

} // namespace

SpectrumInsightOverlay::SpectrumInsightOverlay(QWidget* stack) : QWidget(stack), _stack(stack) {
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
    setAttribute(Qt::WA_TranslucentBackground);
    setAutoFillBackground(false);
    setStyleSheet("background: transparent;");
    stack->installEventFilter(this);
    Relayout();
    hide(); // shown by Feed when an extra is switched on
}

void SpectrumInsightOverlay::Relayout() {
    setGeometry(_stack->rect());
    raise();
}

bool SpectrumInsightOverlay::eventFilter(QObject* watched, QEvent* event) {
    if (watched == _stack && (event->type() == QEvent::Resize || event->type() == QEvent::Show || event->type() == QEvent::ChildAdded)) {
        Relayout();
    }
    return QWidget::eventFilter(watched, event);
}

void SpectrumInsightOverlay::TraceSpan(int& top, int& height) const {
    top = 0;
    height = std::max(1, this->height() - kRulerStripPx);
}

void SpectrumInsightOverlay::Feed(const std::vector<float>& dbValues, float minDb, float maxDb, double minHz, double maxHz) {
    _markers = qApp->property("InsightMarkers").toBool();
    const QVariant count = qApp->property("InsightMarkerCount");
    _markerCount = count.isValid() ? std::clamp(count.toInt(), 1, 12) : 4;
    const QVariant hold = qApp->property("InsightMarkerHold");
    const double holdSeconds = hold.isValid() ? std::clamp(hold.toInt(), 0, 30) : 3;

    if (!_markers || dbValues.empty()) {
        if (isVisible()) hide();
        _peakHold.Clear();
        _markerPeaks.clear();
        return;
    }
    if (dbValues.size() != _db.size()) { // held indexes point into the old array: start the markers afresh
        _peakHold.Clear();
        _markerPeaks.clear();
    }
    _db = dbValues;
    _minDb = minDb;
    _maxDb = maxDb;
    _minHz = minHz;
    _maxHz = maxHz;
    if (_markers) {
        if (!_clockStarted) { _clock.start(); _clockStarted = true; }
        const size_t tolerance = std::max<size_t>(3, _db.size() / 48);
        _markerPeaks = _peakHold.Update(FindInsightPeaks(_db, static_cast<size_t>(_markerCount) * 2), static_cast<double>(_clock.elapsed()) / 1000.0,
                                        holdSeconds, tolerance, static_cast<size_t>(_markerCount));
    } else {
        _peakHold.Clear();
        _markerPeaks.clear();
    }
    if (!isVisible()) { Relayout(); show(); }
    update();
}

void SpectrumInsightOverlay::paintEvent(QPaintEvent*) {
    if (_db.empty()) return;
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    int top = 0;
    int traceHeight = 1;
    TraceSpan(top, traceHeight);
    const int w = width();
    const float range = std::max(1.0f, _maxDb - _minDb);
    const auto yOf = [&](float db) {
        return top + traceHeight - std::clamp((db - _minDb) / range, 0.0f, 1.0f) * static_cast<float>(traceHeight);
    };
    const auto xOf = [&](size_t index) {
        return _db.size() > 1 ? static_cast<float>(index) * static_cast<float>(w - 1) / static_cast<float>(_db.size() - 1) : 0.0f;
    };

    const QColor accent = AccentColor(QString());
    if (_markers) {
        const auto& peaks = _markerPeaks;
        QFont font = painter.font();
        font.setPixelSize(11);
        font.setBold(true);
        painter.setFont(font);
        const QFontMetrics fm(font);
        const std::vector<QRect> keepClear = DxKeepClearRects(this);
        std::vector<QRect> placed;
        const bool haveHz = _maxHz > _minHz;
        for (const InsightPeak& peak : peaks) {
            const float px = xOf(peak.index);
            const float py = yOf(peak.db);
            QString text = QString::number(static_cast<double>(peak.db), 'f', 0) + " dB";
            if (haveHz) {
                const double hz = _minHz + (_maxHz - _minHz) * static_cast<double>(peak.index) / static_cast<double>(_db.size() - 1);
                text = QString::number(hz / 1.0e6, 'f', 4) + " MHz  " + text;
            }
            const int textW = fm.horizontalAdvance(text) + 8;
            const int textH = fm.height() + 2;
            QRect label(static_cast<int>(px) - textW / 2, static_cast<int>(py) - textH - 8, textW, textH);
            label.moveLeft(std::clamp(label.left(), 2, std::max(2, w - textW - 2)));
            if (label.top() < top + 2) label.moveTop(static_cast<int>(py) + 8); // too near the top: put it under the peak
            const bool blocked = std::any_of(keepClear.begin(), keepClear.end(), [&](const QRect& r) { return r.intersects(label); }) ||
                                 std::any_of(placed.begin(), placed.end(), [&](const QRect& r) { return r.intersects(label.adjusted(-2, -1, 2, 1)); });
            if (blocked) continue;
            placed.push_back(label);
            // No box behind the text (user: the background looked opaque): a thin dark outline keeps it readable over the
            // spectrum instead.
            painter.setPen(QColor(0, 0, 0, 200));
            for (const QPoint& d : {QPoint(-1, 0), QPoint(1, 0), QPoint(0, -1), QPoint(0, 1)}) {
                painter.drawText(label.translated(d), Qt::AlignCenter, text);
            }
            painter.setPen(QColor(255, 255, 255, 240));
            painter.drawText(label, Qt::AlignCenter, text);
            // A small pointer from the label to the peak.
            painter.setPen(QPen(accent, 1.5));
            const int edgeY = label.top() < py ? label.bottom() : label.top();
            painter.drawLine(QPointF(px, edgeY), QPointF(px, py));
            painter.setBrush(accent);
            painter.drawEllipse(QPointF(px, py), 2.5, 2.5);
        }
    }
}

} // namespace hl2::gui
