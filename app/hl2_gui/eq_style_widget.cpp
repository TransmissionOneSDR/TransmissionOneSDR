#include "eq_style_widget.hpp"

#include <QApplication>
#include <QMouseEvent>
#include <QShowEvent>
#include <QTimer>
#include <QPainter>
#include <QPainterPath>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <numbers>

namespace hl2::gui {

namespace {
// One colour per band, cool at the bass end to warm at the treble end.
const QColor kBandColours[10] = {QColor("#7F77DD"), QColor("#378ADD"), QColor("#1D9E75"), QColor("#1D9E75"), QColor("#97C459"),
                                 QColor("#EF9F27"), QColor("#EF9F27"), QColor("#E8703A"), QColor("#D4537E"), QColor("#D4537E")};
const QColor kAccent("#E8703A");
constexpr double kLeft = 34.0, kRight = 12.0, kTop = 22.0, kBottom = 26.0;
// LED columns: no dB scale down the side, and the frequency and the gain both under each column.
constexpr double kColumnsSide = 12.0, kColumnsTop = 10.0, kColumnsBottom = 42.0;
constexpr double kWidestColumn = 52.0;

QColor BandColour(size_t i) { return kBandColours[std::min<size_t>(i, 9)]; }

QString SignedDb(double v) {
    const int r = static_cast<int>(std::lround(v));
    return QString("%1%2").arg(r > 0 ? "+" : "").arg(r);
}

// Smooth curve through the points (Catmull-Rom converted to cubic Beziers).
QPainterPath SmoothPath(const std::vector<QPointF>& p) {
    QPainterPath path;
    if (p.empty()) return path;
    path.moveTo(p[0]);
    for (size_t i = 0; i + 1 < p.size(); ++i) {
        const QPointF p0 = i > 0 ? p[i - 1] : p[i], p1 = p[i], p2 = p[i + 1], p3 = i + 2 < p.size() ? p[i + 2] : p2;
        path.cubicTo(p1 + (p2 - p0) / 6.0, p2 - (p3 - p1) / 6.0, p2);
    }
    return path;
}
} // namespace

EqStyleWidget::EqStyleWidget(QWidget* parent) : QWidget(parent) {
    setMouseTracking(false);
    _timer = new QTimer(this);
    _timer->setInterval(33);   // about 30 pictures a second
    connect(_timer, &QTimer::timeout, this, [this] { Tick(); });
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

const char* EqStyleWidget::StyleName(Style style) {
    switch (style) {
        case Style::SmoothCurve: return "Smooth curve";
        case Style::LedBars: return "LED segment bars";
        case Style::Faders: return "Vertical faders";
        case Style::ColourBars: return "Colour bars with values";
        case Style::ProCurve: return "Pro curve";
        case Style::PillSliders: return "Pill sliders";
        case Style::Knobs: return "Rotary knobs";
        case Style::MirroredBars: return "Mirrored bars";
        case Style::LedColumns: return "LED columns";
    }
    return "";
}

void EqStyleWidget::SetFrequencies(const std::vector<double>& freqHz) {
    _freqHz = freqHz;
    update();
}

void EqStyleWidget::SetSpins(const std::vector<QSpinBox*>& gains) {
    _spins.assign(gains.begin(), gains.end());
    for (auto* spin : gains) {
        if (spin) connect(spin, &QSpinBox::valueChanged, this, [this] { update(); });
    }
    update();
}

void EqStyleWidget::SetSpins(const std::vector<QDoubleSpinBox*>& gains) {
    _spins.assign(gains.begin(), gains.end());
    for (auto* spin : gains) {
        if (spin) connect(spin, &QDoubleSpinBox::valueChanged, this, [this] { update(); });
    }
    update();
}

void EqStyleWidget::SetLevelSource(std::function<std::vector<double>()> levels, std::function<void(bool)> active) {
    _levelSource = std::move(levels);
    _activeCallback = std::move(active);
    UpdateTimer();
}

void EqStyleWidget::SetAnimate(bool on) {
    _animateWanted = on;
    _animate = on && !qApp->property("LowPowerMode").toBool();
    _shown.clear();
    for (size_t i = 0; i < _spins.size(); ++i) _shown.push_back(GainAt(i));
    UpdateTimer();
    update();
}

void EqStyleWidget::UpdateTimer() {
    const bool run = _animate && isVisible();
    if (run && !_timer->isActive()) _timer->start();
    if (!run && _timer->isActive()) _timer->stop();
    if (_activeCallback) _activeCallback(run && static_cast<bool>(_levelSource));
    if (!run) _levels.clear();
}

void EqStyleWidget::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    UpdateTimer();
}

void EqStyleWidget::hideEvent(QHideEvent* event) {
    QWidget::hideEvent(event);
    UpdateTimer();
}

double EqStyleWidget::ShownAt(size_t i) const { return _animate && i < _shown.size() ? _shown[i] : GainAt(i); }

void EqStyleWidget::Tick() {
    if (_shown.size() != _spins.size()) {
        _shown.clear();
        for (size_t i = 0; i < _spins.size(); ++i) _shown.push_back(GainAt(i));
    }
    for (size_t i = 0; i < _shown.size(); ++i) {
        const double target = GainAt(i), d = target - _shown[i];
        _shown[i] = std::abs(d) < 0.02 ? target : _shown[i] + d * 0.35;   // glide: a third of the remaining distance each picture
    }
    if (_levelSource) {
        // Ask for the live levels on every picture, not only when this view appears: the other views of the same EQ (the Settings page and the
        // HUDs) share one on/off switch, and one of them being hidden turned it off and left the rest standing still.
        if (_activeCallback) _activeCallback(true);
        _levels = _levelSource();
    }
    // Nothing moved (no signal, gains at rest): no new picture.
    if (std::vector<int> now = Pictured(); now != _pictured) {
        _pictured = std::move(now);
        update();
    }
}

std::vector<int> EqStyleWidget::Pictured() const {
    // As finely as it can be seen: LED columns light whole segments, the other looks move by about half a dB.
    const double range = DisplayRange();
    const double segments = std::max(1L, std::lround(range - LowestShown(range)));
    std::vector<int> shown;
    for (const double gain : _shown) shown.push_back(static_cast<int>(std::lround(gain * 20.0)));
    for (const double level : _levels) {
        const double fraction = std::clamp((level + 90.0) / 65.0, 0.0, 1.0);
        shown.push_back(static_cast<int>(std::lround(_style == Style::LedColumns ? fraction * segments : level * 2.0)));
    }
    return shown;
}

void EqStyleWidget::SetGradientFills(bool on) {
    _gradient = on;
    update();
}

void EqStyleWidget::SetStyle(Style style) {
    _style = style;
    update();
}

bool EqStyleWidget::Editable() const {
    return !_spins.empty() && _spins.front() && _spins.front()->isEnabled();
}

double EqStyleWidget::MinGain() const {
    if (_spins.empty() || !_spins.front()) return -20.0;
    if (auto* d = qobject_cast<QDoubleSpinBox*>(_spins.front())) return d->minimum();
    if (auto* n = qobject_cast<QSpinBox*>(_spins.front())) return n->minimum();
    return -20.0;
}
double EqStyleWidget::MaxGain() const {
    if (_spins.empty() || !_spins.front()) return 20.0;
    if (auto* d = qobject_cast<QDoubleSpinBox*>(_spins.front())) return d->maximum();
    if (auto* n = qobject_cast<QSpinBox*>(_spins.front())) return n->maximum();
    return 20.0;
}

// The vertical scale: +-12 dB while the bands are small (so the shapes fill the panel), growing in 4 dB steps when a band needs more.
double EqStyleWidget::DisplayRange() const {
    if (_fullScale) return std::max(MaxGain(), 12.0);
    double biggest = 0.0;
    for (size_t i = 0; i < _spins.size(); ++i) biggest = std::max(biggest, std::abs(GainAt(i)));
    return std::min(std::max(12.0, std::ceil(biggest / 4.0) * 4.0), std::max(MaxGain(), 12.0));
}

double EqStyleWidget::GainAt(size_t i) const {
    if (i >= _spins.size() || !_spins[i]) return 0.0;
    if (auto* d = qobject_cast<QDoubleSpinBox*>(_spins[i])) return d->value();
    if (auto* n = qobject_cast<QSpinBox*>(_spins[i])) return n->value();
    return 0.0;
}

QString EqStyleWidget::FreqLabel(size_t i) const {
    if (i >= _freqHz.size()) return {};
    const double f = _freqHz[i];
    return f >= 1000.0 ? QString("%1k").arg(f / 1000.0, 0, 'g', 3) : QString::number(static_cast<int>(f));
}

QRectF EqStyleWidget::PlotRect() const {
    if (_style == Style::LedColumns && _compact) return QRectF(3.0, 4.0, LogicalWidth() - 6.0, LogicalHeight() - 22.0);
    if (_style == Style::LedColumns)
        return QRectF(kColumnsSide, kColumnsTop, LogicalWidth() - 2 * kColumnsSide, LogicalHeight() - kColumnsTop - kColumnsBottom);
    return QRectF(kLeft, kTop, LogicalWidth() - kLeft - kRight, LogicalHeight() - kTop - kBottom);
}

int EqStyleWidget::BandAtX(double x) const {
    const QRectF r = PlotRect();
    const int n = static_cast<int>(_spins.size());
    if (n == 0) return -1;
    return std::clamp(static_cast<int>((x - r.left()) / r.width() * n), 0, n - 1);
}

QPointF EqStyleWidget::KnobCentre(int i) const {
    const int col = i % 5, row = i / 5;
    const double w = LogicalWidth() - 40.0;
    const double rowH = (LogicalHeight() - 10.0) / 2.0;
    return QPointF(20.0 + w * (col + 0.5) / 5.0, 5.0 + rowH * (row + 0.5) - 6.0);
}

double EqStyleWidget::KnobRadius() const {
    return std::clamp(std::min((LogicalWidth() - 40.0) / 10.0 - 8.0, (LogicalHeight() - 10.0) / 4.0 - 14.0), 14.0, 64.0);   // grows with the window
}

int EqStyleWidget::KnobAt(const QPointF& pos) const {
    const double r = KnobRadius() + 8.0;
    for (int i = 0; i < static_cast<int>(_spins.size()); ++i) {
        const QPointF c = KnobCentre(i);
        if (std::hypot(pos.x() - c.x(), pos.y() - c.y()) <= r) return i;
    }
    return -1;
}

void EqStyleWidget::SetGain(int band, double dB) {
    if (band < 0 || band >= static_cast<int>(_spins.size()) || !_spins[band]) return;
    const double value = std::round(std::clamp(dB, MinGain(), MaxGain()));
    if (auto* d = qobject_cast<QDoubleSpinBox*>(_spins[band])) d->setValue(value);
    else if (auto* n = qobject_cast<QSpinBox*>(_spins[band])) n->setValue(static_cast<int>(value));
}

void EqStyleWidget::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(_viewScale, _viewScale);
    const QColor text = palette().color(QPalette::WindowText);
    QColor dim = text;
    dim.setAlpha(150);
    QColor line(128, 128, 128, 70);
    QColor track(128, 128, 128, 55);

    p.setPen(Qt::NoPen);
    // LED columns keep the dark panel of the effect meters they are drawn like, whatever the app's colours.
    p.setBrush(_hudBacking >= 0 ? QColor(0, 0, 0, std::clamp(_hudBacking, 0, 80) * 255 / 100)
               : _style == Style::LedColumns ? QColor(16, 19, 28) : QColor(128, 128, 128, 22));
    p.drawRoundedRect(QRectF(0, 0, LogicalWidth() - 1, LogicalHeight() - 1), 10, 10);

    const size_t n = _spins.size();
    if (n == 0) return;
    const double range = DisplayRange();
    const double lo = LowestShown(range), hi = range;
    const QRectF r = PlotRect();
    auto X = [&](size_t i) { return r.left() + r.width() * (static_cast<double>(i) + 0.5) / static_cast<double>(n); };
    auto Y = [&](double v) { return r.top() + r.height() * (1.0 - (v - lo) / (hi - lo)); };
    QFont small = font();
    small.setPointSizeF(std::max(7.0, font().pointSizeF() - 1.0));
    QFont smallBold = small;
    smallBold.setBold(false);
    const double mid = Y(0.0);
    // Fill for a shape that grows from the 0 dB line to `tipY`: flat colour, or (gradient option) full colour at the tip fading toward zero.
    auto fillFor = [&](const QColor& c, double tipY) -> QBrush {
        if (!_gradient) return QBrush(c);
        QLinearGradient g(0, tipY, 0, mid);
        QColor tip = c.lighter(115);
        QColor base = c;
        base.setAlpha(40);
        g.setColorAt(0.0, tip);
        g.setColorAt(1.0, base);
        return QBrush(g);
    };

    // How full a band's live level is, 0 to 1 (-90 dB empty, -25 dB full).
    auto levelFrac = [&](size_t i) { return i < _levels.size() ? std::clamp((_levels[i] + 90.0) / 65.0, 0.0, 1.0) : 0.0; };
    auto gridAndLabels = [&](bool horizontalLines) {
        p.setFont(small);
        const double step = (hi - lo) > 30.0 ? 10.0 : 5.0;
        for (double d = std::ceil(lo / step) * step; d <= hi + 0.01; d += step) {
            if (horizontalLines) {
                p.setPen(QPen(d == 0.0 ? QColor(128, 128, 128, 120) : line, d == 0.0 ? 1.0 : 0.6, d == 0.0 ? Qt::SolidLine : Qt::DotLine));
                p.drawLine(QPointF(r.left(), Y(d)), QPointF(r.right(), Y(d)));
            }
            p.setPen(dim);
            p.drawText(QRectF(0, Y(d) - 7, kLeft - 6, 14), Qt::AlignRight | Qt::AlignVCenter, QString::number(static_cast<int>(d)));
        }
        p.setPen(dim);
        for (size_t i = 0; i < n; ++i) p.drawText(QRectF(X(i) - 24, LogicalHeight() - kBottom + 4, 48, 16), Qt::AlignCenter, FreqLabel(i));
    };

    switch (_style) {
    case Style::SmoothCurve:
    case Style::ProCurve: {
        gridAndLabels(true);
        if (_animate && _levels.size() >= n) {
            // Live signal: a soft silhouette of how loud each band is right now, behind the curve.
            std::vector<QPointF> lp;
            for (size_t i = 0; i < n; ++i) lp.emplace_back(X(i), r.bottom() - levelFrac(i) * r.height() * 0.85);
            QPainterPath sil = SmoothPath(lp);
            sil.lineTo(X(n - 1), r.bottom());
            sil.lineTo(X(0), r.bottom());
            sil.closeSubpath();
            QColor sc = _style == Style::SmoothCurve ? kAccent : text;
            sc.setAlpha(_style == Style::SmoothCurve ? 55 : 40);
            p.setPen(Qt::NoPen);
            p.setBrush(sc);
            p.drawPath(sil);
        }
        std::vector<QPointF> pts;
        for (size_t i = 0; i < n; ++i) pts.emplace_back(X(i), Y(ShownAt(i)));
        QPainterPath curve = SmoothPath(pts);
        if (_style == Style::SmoothCurve) {
            QPainterPath fill = curve;
            fill.lineTo(X(n - 1), mid);
            fill.lineTo(X(0), mid);
            fill.closeSubpath();
            QColor f = kAccent;
            f.setAlpha(_gradient ? 255 : 50);
            p.setPen(Qt::NoPen);
            if (_gradient) {
                // Colour fades away from the curve toward the zero line, whichever side it is on.
                QLinearGradient g(0, r.top(), 0, r.bottom());
                QColor top = kAccent;
                top.setAlpha(150);
                QColor clear = kAccent;
                clear.setAlpha(0);
                g.setColorAt(0.0, top);
                g.setColorAt(std::clamp((mid - r.top()) / r.height(), 0.01, 0.99), clear);
                g.setColorAt(1.0, top);
                p.setBrush(g);
            } else {
                p.setBrush(f);
            }
            p.drawPath(fill);
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(kAccent, 2.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPath(curve);
            for (const QPointF& pt : pts) {
                p.setPen(QPen(kAccent, 2.0));
                p.setBrush(palette().color(QPalette::Window));
                p.drawEllipse(pt, 5.0, 5.0);
            }
        } else {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(kAccent, 3.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPath(curve);
            for (size_t i = 0; i < n; ++i) {
                p.setPen(Qt::NoPen);
                p.setBrush(BandColour(i));
                p.drawEllipse(pts[i], 6.5, 6.5);
                p.setBrush(palette().color(QPalette::Window));
                p.drawEllipse(pts[i], 2.6, 2.6);
                if (std::lround(ShownAt(i)) != 0) {
                    const bool up = ShownAt(i) > 0;
                    const QRectF pill(pts[i].x() - 15, pts[i].y() + (up ? -29 : 12), 30, 17);
                    p.setBrush(text);
                    p.drawRoundedRect(pill, 8.5, 8.5);
                    p.setFont(smallBold);
                    p.setPen(palette().color(QPalette::Window));
                    p.drawText(pill, Qt::AlignCenter, SignedDb(ShownAt(i)));
                }
            }
        }
        if (_style == Style::SmoothCurve) {
            p.setFont(small);
            p.setPen(text);
            for (size_t i = 0; i < n; ++i) {
                if (std::lround(ShownAt(i)) == 0) continue;
                const bool up = ShownAt(i) > 0;
                p.drawText(QRectF(X(i) - 20, Y(ShownAt(i)) + (up ? -22 : 8), 40, 14), Qt::AlignCenter, SignedDb(ShownAt(i)));
            }
        }
        break;
    }
    case Style::LedBars: {
        gridAndLabels(false);
        const double seg = 2.0;
        const double bw = std::min(24.0, r.width() / static_cast<double>(n) - 8.0);
        for (size_t i = 0; i < n; ++i) {
            const double v = ShownAt(i);
            for (double k = std::floor(lo / seg) * seg; k < hi; k += seg) {
                const bool on = v >= 0.0 ? (k >= 0.0 && k < v) : (k < 0.0 && k >= v);
                const double a = std::abs(k + (k < 0 ? 0 : seg / 2));
                const QColor col = a >= 0.7 * hi ? QColor("#E24B4A") : (a >= 0.35 * hi ? QColor("#EF9F27") : QColor("#1D9E75"));
                QColor c = on ? col : track;
                p.setPen(Qt::NoPen);
                p.setBrush(c);
                p.drawRoundedRect(QRectF(X(i) - bw / 2, Y(k + seg) + 1, bw, Y(k) - Y(k + seg) - 2), 1.5, 1.5);
            }
        }
        p.setPen(QPen(QColor(128, 128, 128, 120), 1.0));
        p.drawLine(QPointF(r.left(), mid), QPointF(r.right(), mid));
        break;
    }
    case Style::Faders: {
        gridAndLabels(true);
        for (size_t i = 0; i < n; ++i) {
            const double v = ShownAt(i);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(128, 128, 128, 90));
            p.drawRoundedRect(QRectF(X(i) - 1.5, r.top(), 3, r.height()), 1.5, 1.5);
            p.setBrush(fillFor(QColor("#378ADD"), Y(v)));
            p.drawRect(QRectF(X(i) - 1.5, std::min(mid, Y(v)), 3, std::abs(Y(v) - mid)));
            const QRectF cap(X(i) - 11, Y(v) - 7, 22, 14);
            p.setBrush(palette().color(QPalette::Window));
            p.setPen(QPen(QColor("#378ADD"), 1.6));
            p.drawRoundedRect(cap, 3.5, 3.5);
            p.drawLine(QPointF(cap.left() + 5, Y(v)), QPointF(cap.right() - 5, Y(v)));
        }
        break;
    }
    case Style::ColourBars: {
        gridAndLabels(true);
        const double bw = std::min(26.0, r.width() / static_cast<double>(n) - 10.0);
        for (size_t i = 0; i < n; ++i) {
            const double v = ShownAt(i);
            const double y1 = std::min(mid, Y(v)), h = std::max(std::abs(Y(v) - mid), 2.0);
            p.setPen(Qt::NoPen);
            p.setBrush(fillFor(BandColour(i), Y(v)));
            p.drawRoundedRect(QRectF(X(i) - bw / 2, y1, bw, h), 3, 3);
            p.setFont(smallBold);
            p.setPen(text);
            p.drawText(QRectF(X(i) - 24, v >= 0 ? y1 - 16 : y1 + h + 2, 48, 14), Qt::AlignCenter, SignedDb(v));
        }
        break;
    }
    case Style::PillSliders: {
        gridAndLabels(false);
        const double tw = std::min(14.0, r.width() / static_cast<double>(n) - 10.0);
        for (size_t i = 0; i < n; ++i) {
            const double v = ShownAt(i), yv = Y(v);
            p.setPen(Qt::NoPen);
            p.setBrush(track);
            p.drawRoundedRect(QRectF(X(i) - tw / 2, r.top(), tw, r.height()), tw / 2, tw / 2);
            p.setBrush(fillFor(BandColour(i), yv));
            p.drawRoundedRect(QRectF(X(i) - tw / 2, std::min(mid, yv), tw, std::max(std::abs(yv - mid), tw / 2)), tw / 2, tw / 2);
            p.setBrush(palette().color(QPalette::Window));
            p.setPen(QPen(BandColour(i), 3.0));
            p.drawEllipse(QPointF(X(i), yv), tw * 0.78, tw * 0.78);
            p.setFont(smallBold);
            p.setPen(text);
            p.drawText(QRectF(X(i) - 24, 2, 48, 16), Qt::AlignCenter, SignedDb(v));
        }
        p.setPen(QPen(QColor(128, 128, 128, 120), 0.8, Qt::DotLine));
        p.drawLine(QPointF(r.left(), mid), QPointF(r.right(), mid));
        break;
    }
    case Style::Knobs: {
        const double rad = KnobRadius();
        for (size_t i = 0; i < n; ++i) {
            const QPointF c = KnobCentre(static_cast<int>(i));
            const double v = ShownAt(i);
            const double zeroAng = 90.0 + 0.0;   // straight up
            // Arc runs 270 degrees: from lower-left (225) over the top to lower-right (-45). Qt angles are counter-clockwise from 3 o'clock.
            const double startQt = 225.0, spanQt = -270.0;
            const QRectF box(c.x() - rad, c.y() - rad, 2 * rad, 2 * rad);
            p.setBrush(Qt::NoBrush);
            const double pen = std::clamp(rad * 0.16, 4.0, 8.0);
            p.setPen(QPen(track, pen, Qt::SolidLine, Qt::RoundCap));
            p.drawArc(box, static_cast<int>(startQt * 16), static_cast<int>(spanQt * 16));
            // 0 dB notch: a small tick across the ring straight up, so the neutral position is always visible.
            p.setPen(QPen(dim, 1.6, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(c.x(), c.y() - rad - pen * 0.5 - 2.5), QPointF(c.x(), c.y() - rad + pen * 0.5 + 2.5));
            const double frac = (v - lo) / (hi - lo);
            const double angQt = startQt + spanQt * frac;
            p.setPen(QPen(BandColour(i), pen, Qt::SolidLine, Qt::RoundCap));
            p.drawArc(box, static_cast<int>(zeroAng * 16), static_cast<int>((angQt - zeroAng) * 16));
            const double t = angQt * std::numbers::pi / 180.0;
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(128, 128, 128, 40));
            p.drawEllipse(c, rad - pen - 3, rad - pen - 3);
            // Pointer: a short marker near the ring, with a dot at the hub.
            p.setPen(QPen(text, std::clamp(rad * 0.07, 2.2, 4.0), Qt::SolidLine, Qt::RoundCap));
            p.drawLine(QPointF(c.x() + (rad - pen - 14) * std::cos(t), c.y() - (rad - pen - 14) * std::sin(t)),
                       QPointF(c.x() + (rad - pen - 3) * std::cos(t), c.y() - (rad - pen - 3) * std::sin(t)));
            p.setPen(Qt::NoPen);
            p.setBrush(dim);
            p.drawEllipse(c, 3.0, 3.0);
            p.setFont(smallBold);
            p.setPen(text);
            p.drawText(QRectF(c.x() - 40, c.y() + rad + 2, 80, 14), Qt::AlignCenter, QString("%1 dB").arg(SignedDb(v)));
            p.setFont(small);
            p.setPen(dim);
            p.drawText(QRectF(c.x() - 40, c.y() + rad + 15, 80, 13), Qt::AlignCenter, FreqLabel(i));
        }
        break;
    }
    case Style::MirroredBars: {
        gridAndLabels(true);
        for (size_t i = 0; i < n; ++i) {
            const double v = ShownAt(i);
            for (int k = 0; k < 3; ++k) {
                const double sc = k == 1 ? 1.0 : 0.55;
                const double yv = mid + (Y(v) - mid) * sc;
                QColor c = BandColour(i);
                c.setAlpha(k == 1 ? 255 : 115);
                p.setPen(Qt::NoPen);
                p.setBrush(_gradient ? fillFor(c, yv) : QBrush(c));
                const double x = X(i) + (k - 1) * 8.0;
                p.drawRoundedRect(QRectF(x - 2.75, std::min(mid, yv), 5.5, std::max(std::abs(yv - mid), 3.0)), 2.75, 2.75);
            }
        }
        break;
    }
    case Style::LedColumns: {
        // The effect meters' LED columns (user, 2026-12-14), one segment for each dB. While animating, a column is lit by how loud its band
        // is right now and the gain is a white marker on it, with the segments below the marker faintly tinted so the setting still shows
        // when there is no audio. Without animation the column is simply lit up to the gain.
        const bool live = _animate && _levels.size() >= n;
        const int segments = std::max(1, static_cast<int>(std::lround(hi - lo)));
        const double pitch = r.height() / segments;
        const double bw = _compact ? std::max(3.0, r.width() / static_cast<double>(n) - 3.0)
                                   : std::max(6.0, std::min(kWidestColumn, r.width() / static_cast<double>(n) - 10.0));
        const QColor unlit(29, 34, 51), name(207, 214, 228), figure(241, 243, 248);
        p.setPen(Qt::NoPen);
        for (size_t i = 0; i < n; ++i) {
            const int set = static_cast<int>(std::lround(ShownAt(i) - lo));
            const int lit = live ? static_cast<int>(std::lround(levelFrac(i) * segments)) : set;
            for (int s = 0; s < segments; ++s) {
                const QRectF segment(X(i) - bw / 2, r.bottom() - (s + 1) * pitch, bw, pitch * 0.64);
                QColor c = s < lit ? BandColour(i) : unlit;
                if (_gradient && s < lit) c.setAlpha(100 + 155 * (s + 1) / lit);
                p.fillRect(segment, c);   // not rounded: hundreds of rounded ones, thirty times a second, cost too much
                if (live && s >= lit && s < set) {
                    QColor tint = BandColour(i);
                    tint.setAlpha(65);
                    p.fillRect(segment, tint);
                }
            }
            if (live) {
                p.setBrush(figure);
                p.drawRoundedRect(QRectF(X(i) - bw / 2, r.bottom() - (ShownAt(i) - lo) * pitch - 1.5, bw, 3.0), 1.5, 1.5);
            }
        }
        if (lo < 0.0) {
            p.setPen(QPen(QColor(241, 243, 248, 110), 1.0, Qt::DashLine));   // 0 dB
            p.drawLine(QPointF(r.left(), mid), QPointF(r.right(), mid));
        }
        p.setFont(small);
        for (size_t i = 0; i < n; ++i) {
            p.setPen(name);
            if (_compact) {   // every third frequency fits; a very narrow one names a low, a middle and a high band
                const bool named = r.width() < 120.0 ? (i == 1 || i == n / 2 || i + 2 == n) : i % 3 == 0;
                if (named) p.drawText(QRectF(X(i) - 24, r.bottom() + 3, 48, 14), Qt::AlignCenter, FreqLabel(i));
                continue;
            }
            p.drawText(QRectF(X(i) - 24, r.bottom() + 5, 48, 16), Qt::AlignCenter, FreqLabel(i));
            p.setPen(figure);
            p.drawText(QRectF(X(i) - 24, r.bottom() + 22, 48, 16), Qt::AlignCenter, lo < 0.0 ? SignedDb(ShownAt(i)) : QString::number(std::lround(ShownAt(i))));
        }
        break;
    }
    }
    // Live levels beside each band (bars, LEDs, sliders, bars) or under each knob.
    if (_animate && _levels.size() >= n && _style != Style::SmoothCurve && _style != Style::ProCurve && _style != Style::LedColumns) {
        for (size_t i = 0; i < n; ++i) {
            const double f = levelFrac(i);
            if (_style == Style::Knobs) {
                const QPointF c = KnobCentre(static_cast<int>(i));
                const double rad = KnobRadius();
                const QRectF bar(c.x() - 18, c.y() + rad + 30, 36, 3.5);
                p.setPen(Qt::NoPen);
                p.setBrush(track);
                p.drawRoundedRect(bar, 1.7, 1.7);
                p.setBrush(BandColour(i));
                p.drawRoundedRect(QRectF(bar.left(), bar.top(), bar.width() * f, bar.height()), 1.7, 1.7);
            } else {
                const double half = std::min(14.0, r.width() / static_cast<double>(n) / 2.0 - 5.0);
                const double h = std::max(f * r.height() * 0.9, 1.0);
                QColor c = BandColour(i);
                c.setAlpha(190);
                p.setPen(Qt::NoPen);
                p.setBrush(c);
                p.drawRoundedRect(QRectF(X(i) + half + 3.0, r.bottom() - h, 3.5, h), 1.7, 1.7);
            }
        }
    }
}

void EqStyleWidget::mousePressEvent(QMouseEvent* event) {
    if (event->modifiers() & Qt::ControlModifier) {   // Ctrl + drag moves the item on a HUD: leave it to the HUD window
        event->ignore();
        return;
    }
    if (event->button() != Qt::LeftButton || !Editable()) return;
    if (_style == Style::Knobs) {
        _dragBand = KnobAt((event->position() / _viewScale));
        if (_dragBand < 0) return;
        _dragStartY = (event->position() / _viewScale).y();
        _dragStartGain = GainAt(static_cast<size_t>(_dragBand));
        return;
    }
    _dragBand = BandAtX((event->position() / _viewScale).x());
    mouseMoveEvent(event);
}

void EqStyleWidget::mouseMoveEvent(QMouseEvent* event) {
    if (_dragBand < 0 || !Editable() || !(event->buttons() & Qt::LeftButton)) return;
    if (_style == Style::Knobs) {
        SetGain(_dragBand, _dragStartGain + (_dragStartY - (event->position() / _viewScale).y()) / 3.0);
        return;
    }
    const QRectF r = PlotRect();
    const double range = DisplayRange();
    const double lo = LowestShown(range), hi = range;
    const double v = hi - ((event->position() / _viewScale).y() - r.top()) / r.height() * (hi - lo);
    SetGain(_dragBand, v);
}

void EqStyleWidget::mouseReleaseEvent(QMouseEvent*) { _dragBand = -1; }

void EqStyleWidget::mouseDoubleClickEvent(QMouseEvent* event) {
    if (!Editable()) return;
    const int band = _style == Style::Knobs ? KnobAt((event->position() / _viewScale)) : BandAtX((event->position() / _viewScale).x());
    SetGain(band, 0.0);
}

void EqStyleWidget::wheelEvent(QWheelEvent* event) {
    if (!Editable()) return;
    const int band = _style == Style::Knobs ? KnobAt((event->position() / _viewScale)) : BandAtX((event->position() / _viewScale).x());
    if (band < 0) return;
    SetGain(band, GainAt(static_cast<size_t>(band)) + (event->angleDelta().y() > 0 ? 1.0 : -1.0));
    event->accept();
}

} // namespace hl2::gui
