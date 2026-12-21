#pragma once

#include <algorithm>
#include <cmath>
#include <functional>
#include <vector>

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QSettings>
#include <QStringList>
#include <QWidget>

#include "theme.hpp"

// The receive equaliser's free curve (2026-12-08): the operator places the points, instead of using the ten fixed bands.
// Both receivers use the one curve, as they do the ten bands.
namespace hl2::gui {

struct EqPoint {
    double hz = 1000.0;
    double db = 0.0;
};

inline constexpr double kFreeEqLowHz = 20.0;
inline constexpr double kFreeEqHighHz = 16000.0;
inline constexpr double kFreeEqRangeDb = 20.0;
inline constexpr std::size_t kFreeEqMaxPoints = 24;

/// "hz:db;hz:db;..." to points, in frequency order and held within the limits. Anything unreadable is left out; fewer than two
/// points give the flat starting curve.
inline std::vector<EqPoint> ParseEqCurve(const QString& text) {
    std::vector<EqPoint> points;
    for (const QString& part : text.split(';', Qt::SkipEmptyParts)) {
        const QStringList pair = part.split(':');
        if (pair.size() != 2 || points.size() >= kFreeEqMaxPoints) continue;
        bool okHz = false, okDb = false;
        const double hz = pair[0].toDouble(&okHz), db = pair[1].toDouble(&okDb);
        if (!okHz || !okDb || !std::isfinite(hz) || !std::isfinite(db)) continue;
        points.push_back({std::clamp(hz, kFreeEqLowHz, kFreeEqHighHz), std::clamp(db, -kFreeEqRangeDb, kFreeEqRangeDb)});
    }
    std::sort(points.begin(), points.end(), [](const EqPoint& a, const EqPoint& b) { return a.hz < b.hz; });
    if (points.size() < 2) points = {{100.0, 0.0}, {300.0, 0.0}, {1000.0, 0.0}, {2000.0, 0.0}, {3000.0, 0.0}};
    return points;
}

inline QString FormatEqCurve(const std::vector<EqPoint>& points) {
    QStringList parts;
    for (const EqPoint& p : points) parts << QString("%1:%2").arg(p.hz, 0, 'f', 0).arg(p.db, 0, 'f', 1);
    return parts.join(';');
}

/// Click an empty place to add a point, drag a point to move it, right-click a point to remove it.
class FreeEqCurveWidget : public QWidget {
public:
    FreeEqCurveWidget(QString key, std::function<void()> changed, QWidget* parent = nullptr)
        : QWidget(parent), _key(std::move(key)), _changed(std::move(changed)), _points(ParseEqCurve(QSettings().value(_key).toString())) {
        setMinimumHeight(220);
        setToolTip("<qt>Your own receive equaliser curve. Click an empty place to add a point, drag a point to move it, right-click a point "
                   "to remove it. Frequency runs left to right, boost and cut up and down.</qt>");
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.fillRect(rect(), QColor(0x0b, 0x0c, 0x0f));
        const QRectF area = Plot();
        painter.setPen(QColor(255, 255, 255, 40));
        for (const double db : {-20.0, -10.0, 0.0, 10.0, 20.0}) {
            const double y = At({kFreeEqLowHz, db}).y();
            painter.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
            painter.drawText(QPointF(4, y + 4), QString::number(db));
        }
        for (const double hz : {50.0, 100.0, 300.0, 1000.0, 3000.0, 6000.0, 10000.0}) {
            const double x = At({hz, 0.0}).x();
            painter.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
            painter.drawText(QPointF(x - 12, height() - 4), hz >= 1000 ? QString("%1k").arg(hz / 1000) : QString::number(hz));
        }
        const QColor accent = AccentColorFor(this);
        QPainterPath path(At(_points.front()));
        for (const EqPoint& p : _points) path.lineTo(At(p));
        painter.setPen(QPen(accent, 2));
        painter.drawPath(path);
        painter.setBrush(accent);
        for (const EqPoint& p : _points) painter.drawEllipse(At(p), 5, 5);
    }

    void mousePressEvent(QMouseEvent* event) override {
        const int found = Near(event->position());
        if (event->button() == Qt::RightButton) {
            if (found >= 0 && _points.size() > 2) {
                _points.erase(_points.begin() + found);
                Commit();
            }
            return;
        }
        if (event->button() != Qt::LeftButton) return;
        _dragged = found;
        if (_dragged < 0 && _points.size() < kFreeEqMaxPoints) {
            const EqPoint added = From(event->position());
            const auto where = std::find_if(_points.begin(), _points.end(), [&added](const EqPoint& p) { return p.hz > added.hz; });
            _dragged = static_cast<int>(_points.insert(where, added) - _points.begin());
            Commit();
        }
    }

    void mouseMoveEvent(QMouseEvent* event) override {
        if (_dragged < 0) return;
        EqPoint moved = From(event->position());
        // A point stays between its neighbours, so the order never changes while it is held.
        if (_dragged > 0) moved.hz = (std::max)(moved.hz, _points[_dragged - 1].hz + 1.0);
        if (_dragged + 1 < static_cast<int>(_points.size())) moved.hz = (std::min)(moved.hz, _points[_dragged + 1].hz - 1.0);
        _points[_dragged] = moved;
        update();
    }

    void mouseReleaseEvent(QMouseEvent*) override {
        if (_dragged >= 0) Commit();
        _dragged = -1;
    }

    void contextMenuEvent(QContextMenuEvent* event) override { event->accept(); }   // the right button removes points here

private:
    [[nodiscard]] QRectF Plot() const { return QRectF(30, 8, (std::max)(1, width() - 40), (std::max)(1, height() - 30)); }
    [[nodiscard]] QPointF At(const EqPoint& p) const {
        const QRectF a = Plot();
        const double x = std::log(p.hz / kFreeEqLowHz) / std::log(kFreeEqHighHz / kFreeEqLowHz);
        return {a.left() + x * a.width(), a.center().y() - p.db / kFreeEqRangeDb * a.height() / 2.0};
    }
    [[nodiscard]] EqPoint From(const QPointF& at) const {
        const QRectF a = Plot();
        const double x = std::clamp((at.x() - a.left()) / a.width(), 0.0, 1.0);
        const double db = (a.center().y() - at.y()) / (a.height() / 2.0) * kFreeEqRangeDb;
        return {std::round(kFreeEqLowHz * std::pow(kFreeEqHighHz / kFreeEqLowHz, x)), std::clamp(db, -kFreeEqRangeDb, kFreeEqRangeDb)};
    }
    [[nodiscard]] int Near(const QPointF& at) const {
        for (std::size_t i = 0; i < _points.size(); ++i)
            if (QLineF(At(_points[i]), at).length() <= 10.0) return static_cast<int>(i);
        return -1;
    }
    void Commit() {
        QSettings().setValue(_key, FormatEqCurve(_points));
        update();
        if (_changed) _changed();
    }

    QString _key;
    std::function<void()> _changed;
    std::vector<EqPoint> _points;
    int _dragged = -1;
};

}  // namespace hl2::gui
