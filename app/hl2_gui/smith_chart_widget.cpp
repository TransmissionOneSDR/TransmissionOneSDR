#include "smith_chart_widget.hpp"

#include <QPainter>
#include <QRadialGradient>
#include <QPainterPath>
#include <QPaintEvent>
#include <algorithm>
#include <cmath>

#include "theme.hpp"

namespace hl2::gui {

namespace {
// Standard Smith chart grid values - normalized resistance/reactance rings
// every real Smith chart draws (0.2/0.5/1/2/5 is the conventional set, seen
// on essentially every printed Smith chart and analyzer display).
constexpr double kResistanceRings[] = {0.2, 0.5, 1.0, 2.0, 5.0};
constexpr double kReactanceRings[] = {0.2, 0.5, 1.0, 2.0, 5.0};

// Constant-reactance arcs are only meaningful INSIDE the unit circle - the
// full circle (center (1, 1/x), radius 1/|x|) extends well outside it.
// Sampled rather than solved analytically for the arc endpoints, matching
// this app's own established "sample points, build a QPainterPath" style
// (EqCurveWidget, SwrSweepChartWidget) rather than a closed-form clip.
// Returns a path centered on (0,0) in pixel units (scaled by radiusPx,
// not yet translated to the widget's own center) - callers translate it
// into place. Y is already flipped here (screen Y grows downward, +jX
// should render in the conventional upper half) - same convention the
// widget's own paintEvent uses for its resistance rings and sweep circles.
QPainterPath ReactanceArcPath(double x, double radiusPx) {
    QPainterPath path;
    double cx = 1.0;
    double cy = 1.0 / x;
    double r = 1.0 / std::abs(x);
    bool wasIn = false;
    constexpr int kSteps = 360;
    for (int i = 0; i <= kSteps; i++) {
        double t = 2.0 * M_PI * i / kSteps;
        double gx = cx + r * std::cos(t);
        double gy = cy + r * std::sin(t);
        bool isIn = (gx * gx + gy * gy) <= 1.0 + 1e-6;
        if (isIn) {
            double px = gx * radiusPx;
            double py = -gy * radiusPx;
            if (!wasIn) {
                path.moveTo(px, py);
            } else {
                path.lineTo(px, py);
            }
        }
        wasIn = isIn;
    }
    return path;
}
} // namespace

SmithChartWidget::SmithChartWidget(QWidget* parent) : QWidget(parent) {
    setStyleSheet("background-color: #1a1a1e; border: 1px solid #26282d;");
}

void SmithChartWidget::SetFrequencyRangeMhz(double startMhz, double stopMhz) {
    _startMhz = startMhz;
    _stopMhz = std::max(stopMhz, startMhz + 0.001);
    update();
}

void SmithChartWidget::ClearPoints() {
    _points.clear();
    update();
}

void SmithChartWidget::AddPoint(double freqMhz, double swr) {
    _points.push_back({freqMhz, swr});
    update();
}

void SmithChartWidget::paintEvent(QPaintEvent* event) {
    QWidget::paintEvent(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    const int w = width();
    const int h = height();
    const int margin = 30;
    const double radiusPx = (std::min(w, h) - 2.0 * margin) / 2.0;
    const double centerXPx = w / 2.0;
    const double centerYPx = h / 2.0;
    auto toPixel = [radiusPx](double gammaComponent) { return gammaComponent * radiusPx; };
    auto gammaToPoint = [&](double gr, double gi) {
        return QPointF(centerXPx + toPixel(gr), centerYPx - toPixel(gi));
    };

    // Outer unit circle (|Gamma|=1, the r=0 resistance ring - every real
    // Smith chart's own boundary).
    painter.setPen(QPen(QColor("#4a4a50"), 1.5));
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(QPointF(centerXPx, centerYPx), radiusPx, radiusPx);

    // Real axis (the r-axis, x=0 line) - the one reactance "ring" that's
    // actually a straight line (a circle of infinite radius).
    painter.setPen(QPen(QColor("#3a3a40"), 1));
    painter.drawLine(QPointF(centerXPx - radiusPx, centerYPx), QPointF(centerXPx + radiusPx, centerYPx));

    // Constant-resistance rings - each one is a full circle entirely
    // inside (or tangent to) the unit circle, center (r/(r+1), 0), radius
    // 1/(r+1) - standard Smith chart geometry, no clipping needed.
    painter.setPen(QPen(QColor("#33333a"), 1));
    for (double r : kResistanceRings) {
        double cx = r / (r + 1.0);
        double cr = 1.0 / (r + 1.0);
        QPointF center = gammaToPoint(cx, 0.0);
        painter.drawEllipse(center, toPixel(cr), toPixel(cr));
    }

    // Constant-reactance arcs (+jX above the real axis, -jX below) -
    // clipped to inside the unit circle via ReactanceArcPath's own sampling.
    for (double x : kReactanceRings) {
        painter.drawPath(ReactanceArcPath(x, radiusPx).translated(centerXPx, centerYPx));
        painter.drawPath(ReactanceArcPath(-x, radiusPx).translated(centerXPx, centerYPx));
    }

    // Sweep points - one constant-|Gamma| circle per measured frequency,
    // NOT a plotted impedance point (see this class's own header remarks
    // for why: SWR magnitude alone can't locate a point on the circle).
    // Color-graded start-frequency (cool blue) -> stop-frequency (warm
    // orange, matching this app's own accent) so the eye can still track
    // "better/worse toward one end of the sweep" - and the best (lowest
    // SWR, smallest circle) match gets a distinct highlighted ring on top,
    // same "make the single most useful number obvious" precedent
    // SwrSweepChartWidget's own best-point marker already established.
    if (!_points.empty()) {
        double freqSpan = std::max(_stopMhz - _startMhz, 0.001);
        auto best = std::min_element(_points.begin(), _points.end(),
            [](const auto& a, const auto& b) { return a.second < b.second; });

        // Soft filled "matched area": a radial gradient inside the best-match circle (the region every measured SWR worse than
        // the best lies outside of), glowing green toward its rim, drawn UNDER the rings (user, 2026-09-21: gradient fills).
        {
            const double bestG = std::clamp((best->second - 1.0) / (best->second + 1.0), 0.0, 1.0);
            const double rPx = toPixel(bestG);
            if (rPx > 1.0) {
                QRadialGradient glow(QPointF(centerXPx, centerYPx), rPx);
                glow.setColorAt(0.0, QColor(46, 204, 113, 15));
                glow.setColorAt(1.0, QColor(46, 204, 113, 95));
                painter.setPen(Qt::NoPen);
                painter.setBrush(glow);
                painter.drawEllipse(QPointF(centerXPx, centerYPx), rPx, rPx);
                painter.setBrush(Qt::NoBrush);
            }
        }

        const QColor accentLight = AccentLightColorFor(this);
        for (const auto& [freqMhz, swr] : _points) {
            double frac = std::clamp((freqMhz - _startMhz) / freqSpan, 0.0, 1.0);
            // Cool blue (#4a90d9) -> this app's own live accent color
            // (theme-aware, 2026-09-13 - was a hardcoded blend endpoint
            // matching the original Orange preset's own light variant).
            int r = static_cast<int>(0x4a + frac * (accentLight.red() - 0x4a));
            int g = static_cast<int>(0x90 + frac * (accentLight.green() - 0x90));
            int b = static_cast<int>(0xd9 + frac * (accentLight.blue() - 0xd9));
            QColor color(r, g, b, 160);
            painter.setPen(QPen(color, 1.5));
            double gamma = std::clamp((swr - 1.0) / (swr + 1.0), 0.0, 1.0);
            painter.drawEllipse(QPointF(centerXPx, centerYPx), toPixel(gamma), toPixel(gamma));
        }

        double bestGamma = std::clamp((best->second - 1.0) / (best->second + 1.0), 0.0, 1.0);
        painter.setPen(QPen(QColor("#2ecc71"), 2.5));
        painter.drawEllipse(QPointF(centerXPx, centerYPx), toPixel(bestGamma), toPixel(bestGamma));
    }

    // Legend - what the rings mean, plus the best-match readout (the one
    // genuinely specific number this chart can honestly give).
    painter.setPen(QColor("#9a9a9e"));
    painter.setFont(QFont("Arial", 9));
    painter.drawText(6, h - 34, w - 12, 16, Qt::AlignLeft,
                      "Rings = constant SWR (true impedance lies somewhere on each ring - phase unknown)");
    if (!_points.empty()) {
        auto best = std::min_element(_points.begin(), _points.end(),
            [](const auto& a, const auto& b) { return a.second < b.second; });
        painter.setPen(QColor("#2ecc71"));
        painter.drawText(6, h - 18, w - 12, 16, Qt::AlignLeft,
                          QString("Best ring: %1 MHz at %2:1").arg(best->first, 0, 'f', 3).arg(best->second, 0, 'f', 2));
    }
}

} // namespace hl2::gui
