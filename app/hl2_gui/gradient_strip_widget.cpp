#include "gradient_strip_widget.hpp"

#include <algorithm>
#include <cmath>

#include <QMouseEvent>
#include <QPainter>
#include <QString>
#include <QStringList>

namespace hl2::gui {

GradientStripWidget::GradientStripWidget(QWidget* parent) : QLabel(parent) {
    setMinimumSize(380, 40);
    setMouseTracking(false);
    ApplyFillStyleSheet();
}

void GradientStripWidget::SetGradient(CustomGradient* gradient) {
    _gradient = gradient;
    _selectedStopIndex = -1;
    ApplyFillStyleSheet();
    SelectionChanged();
    update();
}

void GradientStripWidget::ApplyFillStyleSheet() {
    // See this class's own header remarks (gradient_strip_widget.hpp) for
    // why this - not QPainter::fillRect - is the fill mechanism now.
    if (!_gradient || _gradient->stops.empty()) {
        setStyleSheet("background-color: #14141a; border: 1px solid #3c3c41;");
        return;
    }

    auto sorted = _gradient->stops;
    std::sort(sorted.begin(), sorted.end(),
        [](const GradientStop& a, const GradientStop& b) { return a.offset < b.offset; });

    QStringList parts;
    for (const auto& s : sorted) {
        double offset = std::clamp(s.offset, 0.0, 1.0);
        parts << QString("stop:%1 %2").arg(offset, 0, 'f', 4).arg(QColor(s.r, s.g, s.b).name());
    }
    setStyleSheet(QString("background: qlineargradient(x1:0,y1:0,x2:1,y2:0, %1); border: 1px solid #3c3c41;")
        .arg(parts.join(", ")));
}

int GradientStripWidget::HitTestStop(int pixelX) const {
    if (!_gradient) return -1;
    int w = width();
    for (size_t i = 0; i < _gradient->stops.size(); ++i) {
        // Matches paintEvent's own clamped marker X (endpoint markers draw
        // inset from the true edge so they're not half-clipped) - hit
        // testing against the unclamped true offset would miss clicks on
        // the visible endpoint circles.
        int markerX = std::clamp(static_cast<int>(_gradient->stops[i].offset * w), kMarkerRadius, w - kMarkerRadius);
        if (std::abs(pixelX - markerX) <= kMarkerRadius + 2) return static_cast<int>(i);
    }
    return -1;
}

void GradientStripWidget::SelectStop(int index) {
    _selectedStopIndex = index;
    emit SelectionChanged();
    update();
}

void GradientStripWidget::AddStopAt(int pixelX) {
    if (!_gradient) return;
    int w = width();
    if (w <= 0) return;
    double offset = std::clamp(static_cast<double>(pixelX) / w, 0.0, 1.0);

    // Refuse to add on top of (or immediately next to) an existing stop -
    // matches AddStopAt's own real 0.02 margin.
    for (const auto& s : _gradient->stops) {
        if (std::abs(s.offset - offset) < 0.02) return;
    }

    auto sorted = _gradient->stops;
    std::sort(sorted.begin(), sorted.end(), [](const GradientStop& a, const GradientStop& b) { return a.offset < b.offset; });

    const GradientStop* before = &sorted.front();
    const GradientStop* after = &sorted.back();
    for (const auto& s : sorted) { if (s.offset < offset) before = &s; }
    for (auto it = sorted.rbegin(); it != sorted.rend(); ++it) { if (it->offset > offset) after = &(*it); }

    double t = after->offset > before->offset ? (offset - before->offset) / (after->offset - before->offset) : 0.0;
    GradientStop newStop;
    newStop.offset = offset;
    newStop.r = static_cast<uint8_t>(std::round(before->r + t * (after->r - before->r)));
    newStop.g = static_cast<uint8_t>(std::round(before->g + t * (after->g - before->g)));
    newStop.b = static_cast<uint8_t>(std::round(before->b + t * (after->b - before->b)));

    _gradient->stops.push_back(newStop);
    std::sort(_gradient->stops.begin(), _gradient->stops.end(),
        [](const GradientStop& a, const GradientStop& b) { return a.offset < b.offset; });

    // Re-find the new stop's index after sorting (can't rely on push_back's
    // own index once sorted).
    for (size_t i = 0; i < _gradient->stops.size(); ++i) {
        if (_gradient->stops[i].offset == newStop.offset && _gradient->stops[i].r == newStop.r &&
            _gradient->stops[i].g == newStop.g && _gradient->stops[i].b == newStop.b) {
            SelectStop(static_cast<int>(i));
            break;
        }
    }
    ApplyFillStyleSheet();
    update();
    emit GradientChanged();
}

void GradientStripWidget::SetSelectedStopColor(QColor color) {
    if (!_gradient || _selectedStopIndex < 0 || _selectedStopIndex >= static_cast<int>(_gradient->stops.size())) return;
    auto& stop = _gradient->stops[_selectedStopIndex];
    stop.r = static_cast<uint8_t>(color.red());
    stop.g = static_cast<uint8_t>(color.green());
    stop.b = static_cast<uint8_t>(color.blue());
    ApplyFillStyleSheet();
    update();
    emit GradientChanged();
}

void GradientStripWidget::DeleteSelectedStop() {
    if (!_gradient || _selectedStopIndex < 0 || _selectedStopIndex >= static_cast<int>(_gradient->stops.size())) return;
    const auto& stop = _gradient->stops[_selectedStopIndex];
    if (stop.offset == 0.0 || stop.offset == 1.0) return; // endpoints aren't deletable

    _gradient->stops.erase(_gradient->stops.begin() + _selectedStopIndex);
    SelectStop(-1);
    ApplyFillStyleSheet();
    emit GradientChanged();
}

void GradientStripWidget::paintEvent(QPaintEvent* event) {
    // Paints this label's own `background: qlineargradient(...)`
    // stylesheet (see ApplyFillStyleSheet's own remarks) - this is now the
    // ENTIRE fill mechanism; nothing below this call draws any fill.
    QLabel::paintEvent(event);

    if (!_gradient || _gradient->stops.empty()) return;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    int w = width();
    int h = height();

    // Markers - drawn from _gradient->stops (unsorted order is fine here,
    // each marker only cares about its own offset/color/index). X position
    // clamped inward by the marker's own radius so the two endpoint stops
    // (offset 0.0/1.0) draw as full circles instead of being half-clipped
    // off the widget's own left/right edge.
    for (size_t i = 0; i < _gradient->stops.size(); ++i) {
        const auto& s = _gradient->stops[i];
        bool isSelected = (static_cast<int>(i) == _selectedStopIndex);

        int markerX = std::clamp(static_cast<int>(s.offset * w), kMarkerRadius, w - kMarkerRadius);
        int markerY = h / 2;

        painter.setPen(QPen(isSelected ? Qt::white : Qt::black, isSelected ? 2 : 1));
        painter.setBrush(QColor(s.r, s.g, s.b));
        painter.drawEllipse(QPoint(markerX, markerY), kMarkerRadius, kMarkerRadius);
    }
}

void GradientStripWidget::mousePressEvent(QMouseEvent* event) {
    if (!_gradient || event->button() != Qt::LeftButton) return;
    int x = static_cast<int>(event->position().x());

    int hit = HitTestStop(x);
    if (hit >= 0) {
        SelectStop(hit);
        // Endpoints (offset 0.0/1.0) never start a drag - see GradientStop's
        // own header remarks for why.
        double offset = _gradient->stops[hit].offset;
        if (offset != 0.0 && offset != 1.0) {
            _isDraggingStop = true;
        }
    }
}

void GradientStripWidget::mouseMoveEvent(QMouseEvent* event) {
    if (!_isDraggingStop || !_gradient || _selectedStopIndex < 0) return;
    int w = width();
    if (w <= 0) return;

    int x = static_cast<int>(event->position().x());
    double offset = std::clamp(static_cast<double>(x) / w, 0.0, 1.0);

    // Clamp between immediate neighbors so stops can't cross/reorder
    // ambiguously - LerpGradientStops assumes ascending order.
    auto sorted = _gradient->stops;
    std::sort(sorted.begin(), sorted.end(), [](const GradientStop& a, const GradientStop& b) { return a.offset < b.offset; });
    double selectedOffset = _gradient->stops[_selectedStopIndex].offset;
    int sortedIndex = -1;
    for (size_t i = 0; i < sorted.size(); ++i) { if (sorted[i].offset == selectedOffset) { sortedIndex = static_cast<int>(i); break; } }
    if (sortedIndex < 0) return;

    double minOffset = sortedIndex > 0 ? sorted[sortedIndex - 1].offset + 0.01 : 0.0;
    double maxOffset = sortedIndex < static_cast<int>(sorted.size()) - 1 ? sorted[sortedIndex + 1].offset - 0.01 : 1.0;
    offset = std::clamp(offset, minOffset, maxOffset);

    _gradient->stops[_selectedStopIndex].offset = offset;
    ApplyFillStyleSheet();
    update();
    emit GradientChanged();
}

void GradientStripWidget::mouseReleaseEvent(QMouseEvent*) {
    _isDraggingStop = false;
}

void GradientStripWidget::mouseDoubleClickEvent(QMouseEvent* event) {
    if (!_gradient || event->button() != Qt::LeftButton) return;
    int x = static_cast<int>(event->position().x());
    if (HitTestStop(x) >= 0) return; // double-click ON a stop does nothing extra
    AddStopAt(x);
    update();
}

} // namespace hl2::gui
