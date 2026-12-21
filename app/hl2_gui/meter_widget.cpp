#include "meter_widget.hpp"
#include "custom_gradient.hpp"
#include "theme.hpp"

#include <QApplication>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QRadialGradient>
#include <QTimer>
#include <vector>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace hl2::gui {

MeterWidget::MeterWidget(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(54);
}

void MeterWidget::SetLabel(const QString& label) {
    _label = label;
    update();
}

void MeterWidget::SetRange(double min, double max) {
    _min = min;
    _max = max;
    update();
}

void MeterWidget::SetValue(double value) {
    _value = value;
    // Peak-hold tracking - a new reading becomes the peak whenever it
    // catches up to (or exceeds) the currently-decaying peak, so the peak
    // marker never lags behind a rising signal.
    if (!_peakInitialized || FillFraction() >= PeakFillFraction()) {
        _peakValue = value;
        _peakTimer.restart();
        _peakInitialized = true;
    }
    update();
}

void MeterWidget::SetValueFormat(const QString& format) {
    _valueFormat = format;
    update();
}

void MeterWidget::SetValueFormatter(std::function<QString(double)> formatter) {
    _formatter = std::move(formatter);
    update();
}

void MeterWidget::SetPeakHoldMarker(bool enabled, int holdMs) {
    _peakMarker = enabled;
    _peakHoldMs = std::max(0, holdMs);
    update();
}

void MeterWidget::SetStickyPeakMarker(bool enabled) {
    _stickyPeak = enabled;
    if (!enabled) _stickyInit = false;
    update();
}

void MeterWidget::FeedStickyPeak(double value) {
    if (!_stickyPeak) return;
    if (!_stickyInit || !_stickyLastFeed.isValid() || _stickyLastFeed.elapsed() > 1500) {   // a new transmission: start again
        _stickyValue = value;
        _stickyInit = true;
    } else if (value > _stickyValue) {
        _stickyValue = value;
    }
    _stickyLastFeed.restart();
    if (!std::isnan(_limitRecommended) && value > _limitRecommended) {   // over the recommended level: the glow (red when it is over the "too hot" level too)
        const OverLevel level = (!std::isnan(_limitTooHot) && value > _limitTooHot) ? OverLevel::TooHot : OverLevel::Over;
        _overLevel = (CurrentOver() == OverLevel::TooHot) ? OverLevel::TooHot : level;   // a red glow still showing is not turned down to amber by the next, smaller peak
        _overActive = true;
        _overClock.restart();
        if (!_overTimer) {
            _overTimer = new QTimer(this);
            _overTimer->setInterval(40);
            connect(_overTimer, &QTimer::timeout, this, [this] {
                if (CurrentOver() == OverLevel::None) _overTimer->stop();
                update();
            });
        }
        if (!_overTimer->isActive()) _overTimer->start();
    }
    update();
}

void MeterWidget::SetPeakLimits(double recommended, double tooHot) {
    _limitRecommended = recommended;
    _limitTooHot = tooHot;
    if (std::isnan(recommended)) _overActive = false;
    update();
}

MeterWidget::OverLevel MeterWidget::CurrentOver() const {
    if (!_overActive || !_overClock.isValid() || _overClock.elapsed() >= kOverGlowMs) return OverLevel::None;
    return _overLevel;
}

void MeterWidget::ResetStickyPeak() {
    _stickyInit = false;
    _overActive = false;
    update();
}

void MeterWidget::mousePressEvent(QMouseEvent* event) {
    if (_stickyPeak && !(event->modifiers() & Qt::ControlModifier)) ResetStickyPeak();   // Ctrl + drag moves a HUD item: not a click on the peak
    QWidget::mousePressEvent(event);
}

QString MeterWidget::ValueText() const {
    const QString over = CurrentOver() == OverLevel::None ? QString() : QString("  OVER");
    if (_stickyPeak && _stickyInit) return FormatValue(_value) + "  pk " + FormatValue(_stickyValue) + over;
    return FormatValue(_value) + over;
}

void MeterWidget::SetTickCount(int count) {
    _tickCount = std::max(2, count);
    update();
}

void MeterWidget::SetUiScale(double scale) {
    _uiScale = std::clamp(scale, 0.5, 4.0);
    setMinimumHeight(static_cast<int>(HeightUnits(_labelsBeside ? 34 : 54) * _uiScale));
    updateGeometry();
    update();
}

void MeterWidget::SetTitlePercent(int percent) {
    percent = std::clamp(percent, 50, 300);
    if (percent == _titlePercent) return;
    _titlePercent = percent;
    SetUiScale(_uiScale);   // the height follows the name
}

QFont MeterWidget::TitleFont() const {
    QFont font(_fontFamily.isEmpty() ? QString("Segoe UI") : _fontFamily, 9, _fontBold ? QFont::DemiBold : QFont::Normal);
    font.setPointSizeF(std::max(1.0, 9.0 * _titlePercent / 100.0 / _uiScale));   // the painter is scaled by _uiScale
    return font;
}

int MeterWidget::TitleRowHeight() const { return std::max(16, QFontMetrics(TitleFont(), this).height()); }

void MeterWidget::SetLabelsBeside(bool on) {
    _labelsBeside = on;
    SetUiScale(_uiScale); // re-applies the height for the new layout
}

QSize MeterWidget::sizeHint() const {
    // Beside the bar the name and reading take their own width, so the bar keeps roughly its usual length.
    const int height = _labelsBeside ? 34 : 54;
    return QSize(static_cast<int>((_labelsBeside ? 300 : 220) * _uiScale), static_cast<int>(HeightUnits(height) * _uiScale));
}

QString MeterWidget::FormatValue(double value) const {
    if (_formatter) return _formatter(value);
    char buf[64];
    std::snprintf(buf, sizeof(buf), _valueFormat.toUtf8().constData(), value);
    return QString::fromUtf8(buf);
}

double MeterWidget::FillFraction() const {
    if (_max <= _min) return 0.0;
    return std::clamp((_value - _min) / (_max - _min), 0.0, 1.0);
}

double MeterWidget::PeakFillFraction() const {
    const qint64 kPeakHoldMs = _peakHoldMs; // frozen at the peak this long (500 ms unless SetPeakHoldMarker changed it)...
    constexpr qint64 kPeakDecayMs = 1200; // ...then falls back over this long
    const double curFrac = FillFraction();
    if (!_peakInitialized) return curFrac;
    const double peakFrac = _max > _min ? std::clamp((_peakValue - _min) / (_max - _min), 0.0, 1.0) : 0.0;
    const qint64 elapsed = _peakTimer.elapsed();
    if (elapsed <= kPeakHoldMs) return std::max(peakFrac, curFrac);
    const double t = std::clamp((elapsed - kPeakHoldMs) / static_cast<double>(kPeakDecayMs), 0.0, 1.0);
    return std::max(peakFrac - t * (peakFrac - curFrac), curFrac);
}

QLinearGradient MeterWidget::GetMeterGradient(int width) const {
    if (_kind == MeterKind::None) return CurrentMeterGradient(width);
    return MeterGradient(_kind, _min, _max, QPointF(0, 0), QPointF(width, 0));
}

// The meters' selected gradient (library choice or built-in preset), independent of any one meter - also used by the new-decode/new-spot
// highlight so it follows the colours chosen for the meters.
QLinearGradient MeterWidget::CurrentMeterGradient(int width) {
    // Meters gradient preset live application, 2026-08-15 - read preset
    // from qApp->property("MeterGradientPreset") and return the corresponding
    // gradient. Presets: Classic VU, Dark Theme, Light Theme, Monochrome, Neon, Tron.
    QLinearGradient grad(0, 0, width, 0);

    // Custom gradient library, 2026-08-15 (user: "we might be better to
    // just use the versions from my other c+ app and bin the ones we made
    // in this app" - the old fixed-4-stop "Custom" option is gone, replaced
    // by a real named library with arbitrary stop count/position - see
    // custom_gradient.hpp's own remarks). Checked BEFORE the built-in preset
    // switch below - a non-empty MeterGradientSelectedId always wins if the
    // referenced gradient still exists; falls through to the built-in
    // presets if empty or the gradient was since deleted.
    QString libraryId = qApp->property("MeterGradientSelectedId").toString();
    if (!libraryId.isEmpty()) {
        if (const auto* gradient = CustomGradientLibrary::Instance().FindById(libraryId)) {
            auto sorted = gradient->stops;
            std::sort(sorted.begin(), sorted.end(), [](const GradientStop& a, const GradientStop& b) { return a.offset < b.offset; });
            for (const auto& s : sorted) grad.setColorAt(s.offset, QColor(s.r, s.g, s.b));
            return grad;
        }
    }

    QString preset = qApp->property("MeterGradientPreset").toString();
    if (preset.isEmpty()) preset = "Classic VU"; // default

    if (preset == "Classic VU") {
        // Original green->amber->red VU gradient
        grad.setColorAt(0.0, QColor("#4caf7d"));
        grad.setColorAt(0.55, QColor("#4caf7d"));
        grad.setColorAt(0.78, QColor("#e0a030"));
        grad.setColorAt(1.0, QColor("#d94f3f"));
    } else if (preset == "Dark Theme") {
        // Dark theme: cyan->yellow->red
        grad.setColorAt(0.0, QColor("#00d4ff"));
        grad.setColorAt(0.55, QColor("#00d4ff"));
        grad.setColorAt(0.78, QColor("#ffff00"));
        grad.setColorAt(1.0, QColor("#ff4444"));
    } else if (preset == "Light Theme") {
        // Light theme: blue->yellow->orange
        grad.setColorAt(0.0, QColor("#4169e1"));
        grad.setColorAt(0.55, QColor("#4169e1"));
        grad.setColorAt(0.78, QColor("#ffd700"));
        grad.setColorAt(1.0, QColor("#ff8c00"));
    } else if (preset == "Monochrome") {
        // Monochrome: gray scale
        grad.setColorAt(0.0, QColor("#606060"));
        grad.setColorAt(0.55, QColor("#808080"));
        grad.setColorAt(0.78, QColor("#a0a0a0"));
        grad.setColorAt(1.0, QColor("#d0d0d0"));
    } else if (preset == "Neon") {
        grad.setColorAt(0.0, QColor("#39ff14"));
        grad.setColorAt(0.55, QColor("#39ff14"));
        grad.setColorAt(0.78, QColor("#fff01f"));
        grad.setColorAt(1.0, QColor("#ff1744"));
    } else if (preset == "Tron") {
        grad.setColorAt(0.0, QColor("#18e7ff"));
        grad.setColorAt(0.55, QColor("#b8fbff"));
        grad.setColorAt(0.78, QColor("#ff9f1c"));
        grad.setColorAt(1.0, QColor("#ff2a1a"));
    } else {
        // Fallback to Classic VU if preset is unrecognized
        grad.setColorAt(0.0, QColor("#4caf7d"));
        grad.setColorAt(0.55, QColor("#4caf7d"));
        grad.setColorAt(0.78, QColor("#e0a030"));
        grad.setColorAt(1.0, QColor("#d94f3f"));
    }

    return grad;
}

QColor MeterWidget::ZoneColor() const {
    if (!std::isnan(_alarmAbove) && _value >= _alarmAbove) return QColor(235, 64, 52);
    if (!std::isnan(_warnAbove) && _value >= _warnAbove) return QColor(255, 176, 0);
    return QColor();
}

namespace {

bool IsArcStyle(const QString& style) { return style == "Arc" || style == "Arc (Peak Hold)"; }
bool IsVintageStyle(const QString& style) { return style.startsWith("Vintage CB"); }
bool IsDialStyle(const QString& style) { return style.startsWith("Needle Dial"); }

// The needle dials (2026-12-21, user: the improved classic needle meter, a dark face and a cream "vintage" face): a face, a pivot below its middle,
// and a scale over +-58 degrees either side of straight up.
struct DialGeom {
    QRectF face;
    QPointF pivot;
    double rx = 10.0, ry = 10.0;   // the scale line is an ellipse, so a wide meter gets a wide scale
    // A point on the scale at `frac`, `d` pixels outside it (negative: inside); `k` shrinks the whole scale (the inner dBm scale).
    QPointF Point(double d, double frac, double k = 1.0) const {
        const double a = (-58.0 + 116.0 * std::clamp(frac, 0.0, 1.0)) * M_PI / 180.0;
        return {pivot.x() + (rx * k + d) * std::sin(a), pivot.y() - (ry * k + d) * std::cos(a)};
    }
};
DialGeom DialGeometry(int w, int gaugeTop, int gaugeHeight) {
    DialGeom g;
    g.face = QRectF(1, gaugeTop, std::max(20, w - 2), std::max(16, gaugeHeight - 2));
    g.pivot = QPointF(g.face.center().x(), g.face.bottom() - 5.0);
    g.ry = std::max(10.0, g.face.height() - 12.0);
    g.rx = std::max(10.0, std::min((g.face.width() / 2.0 - 8.0) / 0.85, 3.2 * g.ry));
    return g;
}

// The four lamp colours of the vintage CB meter: face highlight (lit centre), face edge, and the printed ink.
struct Lamp { QColor centre, edge, ink; };
Lamp LampFor(int lamp) {
    switch (lamp) {
        case 1: return {QColor(255, 214, 140), QColor(214, 138, 36), QColor(60, 30, 5)};     // amber
        case 2: return {QColor(214, 245, 196), QColor(128, 186, 112), QColor(16, 52, 18)};   // green
        case 3: return {QColor(222, 240, 255), QColor(120, 168, 214), QColor(10, 28, 56)};   // ice blue
        default: return {QColor(250, 240, 200), QColor(214, 196, 138), QColor(40, 32, 18)};  // cream
    }
}

int LampOfStyle(const QString& style) {
    if (style.contains("Amber")) return 1;
    if (style.contains("Green")) return 2;
    if (style.contains("Blue")) return 3;
    return 0;
}

// The geometry of the vintage meter: the face, and the (elliptical) scale line as a function of the fraction along it, so a wide meter gets a wide scale. The pivot is below the face.
struct VintageGeom {
    QRectF face;
    QPointF pivot;
    double rx, ry;
    static constexpr double kStart = 150.0, kEnd = 30.0;
    QPointF Point(double frac, double scale = 1.0) const {
        const double deg = kStart + std::clamp(frac, 0.0, 1.0) * (kEnd - kStart);
        const double rad = deg * M_PI / 180.0;
        const QPointF onScale(pivot.x() + rx * std::cos(rad), pivot.y() - ry * std::sin(rad));
        return pivot + (onScale - pivot) * scale;
    }
};
VintageGeom VintageGeometry(int w, int gaugeTop, int gaugeHeight) {
    VintageGeom g;
    g.face = QRectF(1, gaugeTop, std::max(20, w - 2), std::max(16, gaugeHeight - 2));
    g.pivot = QPointF(g.face.center().x(), g.face.bottom() + 0.25 * g.face.height());
    g.rx = std::max(10.0, g.face.width() / 2.0 - 10.0);
    g.ry = 1.02 * g.face.height();
    return g;
}

}  // namespace

void MeterWidget::PaintArcStyle(QPainter& p, int w, int gaugeTop, int gaugeHeight, bool showPeak) const {
    const double radius = std::max(8.0, std::min(w / 2.0 - 6.0, static_cast<double>(gaugeHeight) - 6.0));
    const QPointF centre(w / 2.0, gaugeTop + gaugeHeight - 3.0);
    const QRectF r(centre.x() - radius, centre.y() - radius, radius * 2, radius * 2);
    const double frac = FillFraction();
    p.setBrush(Qt::NoBrush);
    QPen track(QColor("#26282d"), 6);
    track.setCapStyle(Qt::FlatCap);
    p.setPen(track);
    p.drawArc(r, 180 * 16, -180 * 16);
    if (TronLook(_kind)) {
        const QLinearGradient colours = GetMeterGradient(w);
        const QColor tone = SampleGradientColor(colours, frac);   // this style colours the whole arc by the reading
        DrawTronArcGrid(p, r, 6);
        DrawTronArcGlow(p, r, 6, frac > 0.002 ? frac : 0.0, [tone](double) { return tone; });
    }
    if (frac > 0.002) {
        QPen value(SampleGradientColor(GetMeterGradient(w), frac), 6);
        value.setCapStyle(Qt::FlatCap);
        p.setPen(value);
        p.drawArc(r, 180 * 16, static_cast<int>(-180.0 * frac * 16));
    }
    p.setPen(QPen(QColor("#7a7a7e"), 1));   // tick marks outside the arc, every tenth
    for (int i = 0; i <= 10; ++i) {
        const double rad = (180.0 - 18.0 * i) * M_PI / 180.0;
        const double inner = radius + 4.0, outer = radius + (i % 5 == 0 ? 8.0 : 6.0);
        p.drawLine(QPointF(centre.x() + inner * std::cos(rad), centre.y() - inner * std::sin(rad)), QPointF(centre.x() + outer * std::cos(rad), centre.y() - outer * std::sin(rad)));
    }
    p.setPen(QColor("#7a7a7e"));   // the end values under the ends of the arc
    const QFontMetrics fm = p.fontMetrics();
    const QString lo = FormatValue(_min), hi = FormatValue(_max);
    p.drawText(QPointF(std::max(0.0, centre.x() - radius - fm.horizontalAdvance(lo) / 2.0), centre.y() + fm.ascent() - 1), lo);
    p.drawText(QPointF(std::min(static_cast<double>(w - fm.horizontalAdvance(hi)), centre.x() + radius - fm.horizontalAdvance(hi) / 2.0), centre.y() + fm.ascent() - 1), hi);
    if (showPeak) {
        const double peakFrac = PeakFillFraction();
        if (peakFrac > frac + 0.005) DrawScaleMarker(p, "Arc", w, gaugeTop, gaugeHeight, peakFrac, QColor("#ffffff"), 1.0);
    }
}

void MeterWidget::PaintVintageCbStyle(QPainter& p, int w, int gaugeTop, int gaugeHeight, int lamp, bool showPeak) const {
    const VintageGeom g = VintageGeometry(w, gaugeTop, gaugeHeight);
    const Lamp colours = LampFor(lamp);
    p.save();
    // The black bezel and the lit face: a lighter centre fading to the lamp's edge colour, as a bulb lights the card from behind.
    p.setPen(Qt::NoPen);
    p.setBrush(QColor("#141414"));
    p.drawRoundedRect(g.face.adjusted(-1, -1, 1, 1), 4, 4);
    QRadialGradient glow(g.face.center().x(), g.face.center().y() + g.face.height() * 0.2, std::max(g.face.width() * 0.55, 30.0));
    glow.setColorAt(0.0, colours.centre);
    glow.setColorAt(1.0, colours.edge);
    p.setBrush(glow);
    p.drawRoundedRect(g.face, 3, 3);
    QPainterPath clip;
    clip.addRoundedRect(g.face, 3, 3);
    p.setClipPath(clip);
    // The printed scale: a thin ink arc, a red zone over the last fifth, ticks, and three numbers.
    const auto path = [&](double from, double to) {
        QPainterPath line;
        for (int i = 0; i <= 40; ++i) {
            const QPointF pt = g.Point(from + (to - from) * i / 40.0);
            if (i == 0) line.moveTo(pt);
            else line.lineTo(pt);
        }
        return line;
    };
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(colours.ink, 1.2));
    p.drawPath(path(0.0, 0.8));
    p.setPen(QPen(QColor(200, 30, 24), 2.4));
    p.drawPath(path(0.8, 1.0));
    constexpr int kTicks = 20;
    for (int i = 0; i <= kTicks; ++i) {
        const double f = static_cast<double>(i) / kTicks;
        const bool major = (i % 5 == 0);
        p.setPen(QPen(f > 0.8 ? QColor(200, 30, 24) : colours.ink, major ? 1.4 : 0.9));
        p.drawLine(g.Point(f, 0.97), g.Point(f, major ? 0.84 : 0.90));
    }
    QFont small = p.font();
    small.setPointSizeF(std::max(6.0, small.pointSizeF() - 2.0));
    p.setFont(small);
    p.setPen(colours.ink);
    const QFontMetrics fm(small);
    for (const double f : {0.0, 0.5, 1.0}) {
        const QString text = FormatValue(_min + (_max - _min) * f);
        const QPointF at = g.Point(f, 0.74);
        p.drawText(QPointF(at.x() - fm.horizontalAdvance(text) / 2.0, at.y() + fm.ascent() / 2.0), text);
    }
    const double frac = FillFraction();
    if (showPeak) {
        const double peakFrac = PeakFillFraction();
        if (peakFrac > frac + 0.005) {
            p.setPen(QPen(QColor(colours.ink.red(), colours.ink.green(), colours.ink.blue(), 110), 1.4));
            p.drawLine(g.pivot, g.Point(peakFrac, 0.98));   // the held peak: a faint second needle
        }
    }
    // The needle: a fine black line with a soft shadow beside it.
    p.setPen(QPen(QColor(0, 0, 0, 55), 2.4));
    p.drawLine(g.pivot + QPointF(1.5, 1.0), g.Point(frac, 0.98) + QPointF(1.5, 1.0));
    p.setPen(QPen(QColor("#0a0a0a"), 1.5));
    p.drawLine(g.pivot, g.Point(frac, 0.98));
    p.restore();
}

// The needle dial: an outer scale (S units with +dB for a signal meter, else the meter's own range), a red zone, a fine dBm scale inside when there is room, a marker for the
// held peak, and a tapered needle with a short tail. `vintage` is the cream face; otherwise the dark face that matches the other meters.
void MeterWidget::PaintNeedleDialStyle(QPainter& p, int w, int gaugeTop, int gaugeHeight, bool vintage) const {
    const DialGeom g = DialGeometry(w, gaugeTop, gaugeHeight);
    const QColor face = vintage ? QColor(250, 238, 218) : QColor(22, 24, 28);
    const QColor edge = vintage ? QColor(133, 79, 11) : QColor(60, 64, 72);
    const QColor ink = vintage ? QColor(65, 36, 2) : QColor(225, 225, 228);
    const QColor soft = vintage ? QColor(133, 79, 11) : QColor(150, 150, 156);
    const QColor red = vintage ? QColor(163, 45, 45) : QColor(235, 80, 70);
    const QColor accent = vintage ? QColor(24, 95, 165) : QColor(90, 170, 255);
    p.save();
    p.setPen(QPen(edge, 1));
    p.setBrush(face);
    p.drawRoundedRect(g.face, 5, 5);
    QPainterPath clip;
    clip.addRoundedRect(g.face, 5, 5);
    p.setClipPath(clip);
    p.setBrush(Qt::NoBrush);

    const bool signal = _kind == MeterKind::Signal && _max > _min;
    const auto fracOf = [&](double v) { return _max > _min ? (v - _min) / (_max - _min) : 0.0; };
    const auto polyline = [&](double k, double from, double to) {
        QPainterPath line;
        for (int i = 0; i <= 48; ++i) {
            const QPointF pt = g.Point(0.0, from + (to - from) * i / 48.0, k);
            if (i == 0) line.moveTo(pt);
            else line.lineTo(pt);
        }
        return line;
    };
    // The scale as a list of (fraction, label, major, red).
    struct Mark { double f; QString text; bool major; bool red; };
    std::vector<Mark> marks;
    double redFrom = 0.8;
    if (signal) {
        redFrom = std::clamp(fracOf(-73.0), 0.0, 1.0);   // S9
        for (int i = 0; i <= 9; ++i) {
            const double f = fracOf(-127.0 + 6.0 * i);
            if (f >= 0.0 && f <= 1.0) marks.push_back({f, i == 0 ? QString() : QString::number(i), true, false});
            if (i < 9) {
                const double h = fracOf(-127.0 + 6.0 * i + 3.0);
                if (h >= 0.0 && h <= 1.0) marks.push_back({h, QString(), false, false});
            }
        }
        for (const int over : {20, 40, 60}) {
            const double f = fracOf(-73.0 + over);
            if (f > 0.0 && f <= 1.0) marks.push_back({f, QString("+%1").arg(over), true, true});
        }
    } else {
        for (int i = 0; i <= 20; ++i) {
            const double f = i / 20.0;
            marks.push_back({f, i % 10 == 0 ? FormatValue(_min + (_max - _min) * f) : QString(), i % 5 == 0, f > redFrom + 0.001});
        }
    }
    p.setPen(QPen(ink, 1.6));
    p.drawPath(polyline(1.0, 0.0, redFrom));
    p.setPen(QPen(red, 3.0));
    p.drawPath(polyline(1.0, redFrom, 1.0));
    const bool room = g.ry >= 24.0;
    QFont small = p.font();
    small.setPointSizeF(std::max(6.0, small.pointSizeF() - 2.0));
    const QFontMetrics fm(small);
    for (const Mark& m : marks) {
        p.setPen(QPen(m.red ? red : ink, m.major ? 1.5 : 1.0));
        p.drawLine(g.Point(1.0, m.f), g.Point(m.major ? -7.0 : -4.0, m.f));
        if (room && !m.text.isEmpty() && (!signal || m.red || m.text.toInt() % 2 == 1)) {
            p.setFont(small);
            p.setPen(m.red ? red : ink);
            const QPointF at = g.Point(-15.0, m.f);
            p.drawText(QPointF(at.x() - fm.horizontalAdvance(m.text) / 2.0, at.y() + fm.ascent() / 2.0 - 1.0), m.text);
        }
    }
    if (signal && g.ry >= 72.0) {   // the fine dBm scale inside
        p.setPen(QPen(soft, 1.0));
        p.drawPath(polyline(0.62, 0.0, 1.0));
        for (const int d : {-121, -97, -73, -53, -33}) {
            const double f = fracOf(d);
            if (f < 0.0 || f > 1.0) continue;
            p.setPen(QPen(soft, 1.0));
            p.drawLine(g.Point(0.0, f, 0.62), g.Point(4.0, f, 0.62));
            p.setFont(small);
            const QString text = QString::number(d);
            const QPointF at = g.Point(-9.0, f, 0.62);
            p.drawText(QPointF(at.x() - fm.horizontalAdvance(text) / 2.0, at.y() + fm.ascent() / 2.0 - 1.0), text);
        }
    }
    const double frac = FillFraction();
    const double peak = PeakFillFraction();
    if (peak > frac + 0.005) {   // the held peak: a small marker just outside the scale
        const QPointF tip = g.Point(1.0, peak);
        QPointF out = g.Point(8.0, peak) - tip;
        out /= std::max(1e-6, std::hypot(out.x(), out.y()));
        const QPointF side(-out.y(), out.x());
        p.setPen(Qt::NoPen);
        p.setBrush(accent);
        QPolygonF tri;
        tri << tip << tip + out * 6.0 + side * 3.0 << tip + out * 6.0 - side * 3.0;
        p.drawPolygon(tri);
    }
    // The needle: tapered, with a short tail past the pivot.
    const QPointF tip = g.Point(-5.0, frac);
    QPointF dir = tip - g.pivot;
    dir /= std::max(1e-6, std::hypot(dir.x(), dir.y()));
    const QPointF side(-dir.y(), dir.x()), tail = g.pivot - dir * 9.0;
    p.setPen(Qt::NoPen);
    p.setBrush(vintage ? ink : QColor(240, 240, 242));
    QPolygonF needle;
    needle << tip << g.pivot + side * 2.6 << tail << g.pivot - side * 2.6;
    p.drawPolygon(needle);
    p.drawEllipse(g.pivot, 4.5, 4.5);
    p.setBrush(face);
    p.drawEllipse(g.pivot, 1.6, 1.6);
    p.restore();
}

// A short radial mark at `frac` along the scale of an arc or vintage meter (the sticky peak, the wizard's level). Returns false for the styles it does not know, which draw their own.
bool MeterWidget::DrawScaleMarker(QPainter& p, const QString& style, int w, int gaugeTop, int gaugeHeight, double frac, const QColor& colour, double lengthFactor) const {
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(colour, 2));
    if (IsArcStyle(style)) {
        const double radius = std::max(8.0, std::min(w / 2.0 - 6.0, static_cast<double>(gaugeHeight) - 6.0));
        const QPointF centre(w / 2.0, gaugeTop + gaugeHeight - 3.0);
        const double rad = (180.0 - 180.0 * std::clamp(frac, 0.0, 1.0)) * M_PI / 180.0;
        const double inner = radius - 5.0 * lengthFactor, outer = radius + 4.0 * lengthFactor;
        p.drawLine(QPointF(centre.x() + inner * std::cos(rad), centre.y() - inner * std::sin(rad)), QPointF(centre.x() + outer * std::cos(rad), centre.y() - outer * std::sin(rad)));
        return true;
    }
    if (IsDialStyle(style)) {
        const DialGeom g = DialGeometry(w, gaugeTop, gaugeHeight);
        p.save();
        QPainterPath clip;
        clip.addRoundedRect(g.face, 5, 5);
        p.setClipPath(clip);
        p.setPen(QPen(colour, 2.2));
        p.drawLine(g.Point(2.0, frac), g.Point(-9.0, frac));
        p.restore();
        return true;
    }
    if (IsVintageStyle(style)) {
        const VintageGeom g = VintageGeometry(w, gaugeTop, gaugeHeight);
        p.save();
        QPainterPath clip;
        clip.addRoundedRect(g.face, 3, 3);
        p.setClipPath(clip);
        p.setPen(QPen(colour, 2.2));
        p.drawLine(g.Point(frac, 1.02), g.Point(frac, 0.86));
        p.restore();
        return true;
    }
    return false;
}

void MeterWidget::paintEvent(QPaintEvent* /*event*/) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QString style = EffectiveStyle();
    if (_backingPercent > 0) {   // behind everything, in device pixels (before the meter's own scaling)
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, _backingPercent * 255 / 100));
        p.drawRoundedRect(QRectF(0, 0, width(), height()), 5, 5);
    }

    p.scale(_uiScale, _uiScale); // everything below is laid out in unscaled units
    int w = static_cast<int>(width() / _uiScale);
    const QString family = _fontFamily.isEmpty() ? QString("Segoe UI") : _fontFamily;
    const QFont::Weight weight = _fontBold ? QFont::DemiBold : QFont::Normal;
    const QFont labelFont = TitleFont();
    const QFont valueFont(family, 9, weight);
    const QFont tickFont(family, 9);   // the same size as the label and reading (user, 2026-10-29)

    const int titleRow = _labelsBeside ? 16 : TitleRowHeight();
    int gaugeTop = titleRow + 4;
    int fullW = w; // the whole widget width; `w` becomes the bar's own width when the labels sit beside it
    if (_labelsBeside) {
        // Name on the left, live reading on the right of the bar, vertically centred on it (user, 2026-10-16).
        gaugeTop = 2;
        p.setFont(labelFont);
        const int labelW = p.fontMetrics().horizontalAdvance(_label) + 8;
        p.setFont(valueFont);
        const QFontMetrics vfm = p.fontMetrics();
        const int valueW = std::max({vfm.horizontalAdvance(FormatValue(_min)), vfm.horizontalAdvance(FormatValue(_max)),
                                     vfm.horizontalAdvance(ValueText())}) + 8;
        w = std::max(20, fullW - labelW - valueW);
        p.setFont(labelFont);
        p.setPen(AccentColor(_accentPresetOverride));
        const int nameRow = TitleRowHeight();
        DrawText(p, QRect(0, std::max(0, gaugeTop + 6 - nameRow / 2), labelW - 4, nameRow), Qt::AlignLeft | Qt::AlignVCenter, _label);
        p.setFont(valueFont);
        p.setPen(ZoneColor().isValid() ? ZoneColor() : QColor("#e8e8ea"));
        DrawText(p, QRect(labelW + w + 6, gaugeTop - 2, valueW, 16), Qt::AlignLeft | Qt::AlignVCenter, ValueText());
        p.translate(labelW, 0); // the bar and its scale are drawn from here
    } else {
        // Label (top-left, accent color) + live value (top-right, white bold).
        // The reading takes the width it needs (the widest it can show) and the title gets everything else, so a long title is no longer cut
        // at half the width; only a title that still does not fit is shortened, with an ellipsis.
        p.setFont(valueFont);
        const QFontMetrics vfm = p.fontMetrics();
        const int valueW = std::max({vfm.horizontalAdvance(FormatValue(_min)), vfm.horizontalAdvance(FormatValue(_max)), vfm.horizontalAdvance(ValueText())}) + 6;
        p.setFont(labelFont);
        const int labelW = std::max(20, w - valueW);
        p.setPen(AccentColor(_accentPresetOverride));
        DrawText(p, QRect(0, 0, labelW, titleRow), Qt::AlignLeft | Qt::AlignVCenter, p.fontMetrics().elidedText(_label, Qt::ElideRight, labelW));

        p.setFont(valueFont);
        p.setPen(ZoneColor().isValid() ? ZoneColor() : QColor("#e8e8ea"));
        DrawText(p, QRect(w - valueW, 0, valueW, titleRow), Qt::AlignRight | Qt::AlignVCenter, ValueText());
    }

    // Gauge area below the label/value row - same footprint regardless of
    // style, so switching styles never reflows any layout this widget is
    // already placed in.
    const int gaugeHeight = std::max(0, static_cast<int>(height() / _uiScale) - gaugeTop);

    p.setFont(tickFont);
    if (style == "Peak-Hold Bar") {
        PaintPeakHoldBarStyle(p, w, gaugeTop, gaugeHeight);
    } else if (style == "Analog Needle") {
        PaintAnalogNeedleStyle(p, w, gaugeTop, gaugeHeight, false);
    } else if (style == "Analog Needle (Peak Hold)") {
        PaintAnalogNeedleStyle(p, w, gaugeTop, gaugeHeight, true);
    } else if (IsDialStyle(style)) {
        PaintNeedleDialStyle(p, w, gaugeTop, gaugeHeight, style.contains("Vintage"));
    } else if (style == "LED Segments") {
        PaintLedSegmentsStyle(p, w, gaugeTop, gaugeHeight);
    } else if (style == "Dot Row") {
        PaintDotRowStyle(p, w, gaugeTop, gaugeHeight);
    } else if (style == "Arc") {
        PaintArcStyle(p, w, gaugeTop, gaugeHeight, false);
    } else if (style == "Arc (Peak Hold)") {
        PaintArcStyle(p, w, gaugeTop, gaugeHeight, true);
    } else if (IsVintageStyle(style)) {
        PaintVintageCbStyle(p, w, gaugeTop, gaugeHeight, LampOfStyle(style), style.contains("Peak"));
    } else {
        PaintBarStyle(p, w, gaugeTop, gaugeHeight);
    }

    // Sticky peak marker (amber), in every style: a tick across the bar, or on the arc for the needle styles.
    if (_stickyPeak && _stickyInit && _max > _min) {
        const double frac = std::clamp((_stickyValue - _min) / (_max - _min), 0.0, 1.0);
        const QColor amber(255, 176, 0);
        if (DrawScaleMarker(p, style, w, gaugeTop, gaugeHeight, frac, amber, 1.0)) {
            // (an arc or vintage meter: marked on its own scale)
        } else if (style == "Analog Needle" || style == "Analog Needle (Peak Hold)") {
            const double pivotX = w / 2.0;
            const double pivotY = gaugeTop + gaugeHeight - 3.0;
            const double radius = std::max(1.0, static_cast<double>(gaugeHeight) - 3.0);
            const double rad = (150.0 + frac * (30.0 - 150.0)) * M_PI / 180.0;
            p.setPen(QPen(amber, 2));
            p.drawLine(QPointF(pivotX + (radius - 7) * std::cos(rad), pivotY - (radius - 7) * std::sin(rad)),
                       QPointF(pivotX + (radius + 1) * std::cos(rad), pivotY - (radius + 1) * std::sin(rad)));
        } else {
            constexpr int kTrackHeight = 12;
            const double x = std::clamp(frac * w, 0.0, static_cast<double>(w - 2));
            p.setPen(QPen(amber, 2));
            p.drawLine(QPointF(x, gaugeTop), QPointF(x, gaugeTop + kTrackHeight));
        }
    }

    // The recommended peak level from the TX Mic Wizard: a thin green marker, in the same places as the sticky peak marker.
    if (!std::isnan(_limitRecommended) && _max > _min) {
        const double frac = std::clamp((_limitRecommended - _min) / (_max - _min), 0.0, 1.0);
        const QColor green(76, 175, 125);
        if (DrawScaleMarker(p, style, w, gaugeTop, gaugeHeight, frac, green, 1.3)) {
            // (an arc or vintage meter: marked on its own scale)
        } else if (style == "Analog Needle" || style == "Analog Needle (Peak Hold)") {
            const double pivotX = w / 2.0;
            const double pivotY = gaugeTop + gaugeHeight - 3.0;
            const double radius = std::max(1.0, static_cast<double>(gaugeHeight) - 3.0);
            const double rad = (150.0 + frac * (30.0 - 150.0)) * M_PI / 180.0;
            p.setPen(QPen(green, 2));
            p.drawLine(QPointF(pivotX + (radius - 7) * std::cos(rad), pivotY - (radius - 7) * std::sin(rad)),
                       QPointF(pivotX + (radius + 1) * std::cos(rad), pivotY - (radius + 1) * std::sin(rad)));
        } else {
            constexpr int kTrackHeight = 12;
            const double x = std::clamp(frac * w, 0.0, static_cast<double>(w - 2));
            p.setPen(QPen(green, 2));
            p.drawLine(QPointF(x, gaugeTop - 2), QPointF(x, gaugeTop + kTrackHeight + 2));
        }
    }

    // Peak-hold marker for the styles that do not draw one of their own.
    if (_peakMarker && style != "Peak-Hold Bar" && style != "Analog Needle" && style != "Analog Needle (Peak Hold)" && !IsArcStyle(style) &&
        !IsVintageStyle(style) && !IsDialStyle(style)) {
        const double peakFrac = PeakFillFraction();
        if (peakFrac > FillFraction() + 0.005) {
            constexpr int kTrackHeight = 12;
            const double x = std::clamp(peakFrac * w, 0.0, static_cast<double>(w - 2));
            p.setPen(QPen(QColor("#ffffff"), 2));
            p.drawLine(QPointF(x, gaugeTop + 1), QPointF(x, gaugeTop + kTrackHeight - 1));
        }
    }
    // A thin frame in the zone colour round the whole meter (every style).
    if (const QColor zone = ZoneColor(); zone.isValid()) {
        p.resetTransform();
        p.setPen(QPen(zone, 2));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(QRectF(1, 1, width() - 2, height() - 2), 4, 4);
    }
    // The over-level glow: a soft tinted halo round the whole meter that fades out over kOverGlowMs.
    if (const OverLevel over = CurrentOver(); over != OverLevel::None) {
        const double left = 1.0 - static_cast<double>(_overClock.elapsed()) / static_cast<double>(kOverGlowMs);
        const double strength = std::clamp(left * left * (3.0 - 2.0 * left), 0.0, 1.0);   // eased: bright at first, then gone
        const QColor base = over == OverLevel::TooHot ? QColor(235, 64, 52) : QColor(255, 176, 0);
        p.resetTransform();
        p.setPen(Qt::NoPen);
        QColor tint = base;
        tint.setAlphaF(0.22 * strength);
        p.setBrush(tint);
        p.drawRoundedRect(QRectF(1, 1, width() - 2, height() - 2), 4, 4);
        p.setBrush(Qt::NoBrush);
        for (int ring = 0; ring < 3; ++ring) {   // three outlines, outermost faintest: the halo
            QColor c = base;
            c.setAlphaF((0.9 - 0.28 * ring) * strength);
            p.setPen(QPen(c, 2.0 + 2.0 * (2 - ring)));
            const double inset = 1.0 + 2.0 * ring;
            p.drawRoundedRect(QRectF(inset, inset, width() - 2 * inset, height() - 2 * inset), 4, 4);
        }
    }
}

// ---- Styles ----------------------------------------------------------------------------------------------------------------------

QStringList MeterWidget::AvailableStyles() {
    return {"Bar", "Peak-Hold Bar", "Analog Needle", "Analog Needle (Peak Hold)", "Needle Dial A (Dark)", "Needle Dial B (Vintage)", "Arc", "Arc (Peak Hold)",
            "Vintage CB (Cream)", "Vintage CB (Amber)", "Vintage CB (Green)", "Vintage CB (Blue)", "Vintage CB (Cream, Peak Hold)",
            "LED Segments", "Dot Row"};
}

void MeterWidget::SetStyleOverride(const QString& style) {
    // A saved style that is no longer offered (the five "HUD ..." designs, removed 2026-11-29) follows the app's style instead.
    _styleOverride = AvailableStyles().contains(style) ? style : QString();
    update();
}

QString MeterWidget::EffectiveStyle() const {
    return _styleOverride.isEmpty() ? qApp->property("MeterStyle").toString() : _styleOverride;
}

// Text with a dark outline when the meter's text outline is on, so it stays readable over a bright waterfall.
void MeterWidget::DrawText(QPainter& p, const QRect& rect, int flags, const QString& text) const {
    if (_textOutline) {
        p.save();
        p.setPen(QColor(0, 0, 0, 210));
        for (int dx = -1; dx <= 1; ++dx) {
            for (int dy = -1; dy <= 1; ++dy) {
                if (dx != 0 || dy != 0) p.drawText(rect.translated(dx, dy), flags, text);
            }
        }
        p.restore();
    }
    p.drawText(rect, flags, text);
}

void MeterWidget::PaintBarStyle(QPainter& p, int w, int gaugeTop, int /*gaugeHeight*/) const {
    // Original bar style, unchanged - the default so nothing on screen
    // moves for anyone who never opens the new Meter Style combo.
    const int trackHeight = 12;
    QRectF track(0, gaugeTop, w, trackHeight);
    p.setPen(QPen(QColor("#26282d"), 1));
    p.setBrush(QColor("#101114"));
    p.drawRoundedRect(track, 6, 6);

    const bool tron = TronLook(_kind);
    if (tron) DrawTronGrid(p, track.adjusted(1, 1, -1, -1));
    const double frac = FillFraction();
    if (frac > 0.001) {
        QRectF fill(1, gaugeTop + 1, std::max(0.0, frac * w - 2), trackHeight - 2);
        if (tron) DrawTronGlow(p, fill, GetMeterGradient(w));
        p.setPen(Qt::NoPen);
        p.setBrush(GetMeterGradient(w));
        p.drawRoundedRect(fill, 5, 5);
    }

    // Scale ticks underneath, evenly spaced across the real min/max range.
    // Robustness fix, 2026-08-13 (found via an on-screen screenshot of
    // ReceiverPanel's own S-meter squeezed into a too-narrow host - see
    // this session's own plan for the full story): _tickCount labels
    // blindly evenly spaced across a narrow width used to overlap into
    // unreadable garbled text ("-140dBFS84 dBFS..."). A first attempt at
    // fixing this pre-computed "how many ticks fit" from an assumed-even
    // center-to-center spacing - wrong, because the FIRST/LAST labels get
    // clamped inward to stay fully on screen (see drawX's own clamp
    // below), pulling them closer to their neighbor than the even-spacing
    // math assumed and letting them overlap anyway right at the edges,
    // exactly where it was worst in practice. Fixed for real by checking
    // each label's ACTUAL clamped rect against the previously drawn
    // label's rect and simply skipping it if they'd touch - correct by
    // construction regardless of width, font, or edge-clamping, not an
    // estimate. Tick 0 always draws; every later tick draws only if there
    // is real room next to whatever was drawn last.
    PaintScaleTicks(p, w, gaugeTop + trackHeight + 4);
}

void MeterWidget::PaintPeakHoldBarStyle(QPainter& p, int w, int gaugeTop, int gaugeHeight) const {
    // Same bar as PaintBarStyle, plus a bright peak marker line that jumps
    // to each new peak and decays back down - classic pro-audio VU meter
    // behavior for catching brief peaks the eye would otherwise miss.
    PaintBarStyle(p, w, gaugeTop, gaugeHeight);

    const double peakFrac = PeakFillFraction();
    if (peakFrac <= FillFraction() + 0.005) return; // peak has decayed onto the live fill - nothing extra to draw
    constexpr int kTrackHeight = 12;
    const double x = std::clamp(peakFrac * w, 0.0, static_cast<double>(w - 2));
    p.setPen(QPen(QColor("#ffffff"), 2));
    p.drawLine(QPointF(x, gaugeTop + 1), QPointF(x, gaugeTop + kTrackHeight - 1));
}

void MeterWidget::PaintScaleTicks(QPainter& p, int w, int tickTop) const {
    const QColor tickColor("#7a7a7e");
    p.setPen(tickColor);
    const QFontMetrics tickMetrics = p.fontMetrics();
    constexpr int kMinGapPx = 6; // breathing room between adjacent labels

    int lastDrawnRight = std::numeric_limits<int>::min();
    for (int i = 0; i < _tickCount; i++) {
        const double t = _tickCount > 1 ? static_cast<double>(i) / (_tickCount - 1) : 0.0;
        const double tickValue = _min + t * (_max - _min);
        const int x = static_cast<int>(t * w);
        const QString text = FormatValue(tickValue);
        const int textWidth = tickMetrics.horizontalAdvance(text);
        int drawX = x - textWidth / 2;
        drawX = std::clamp(drawX, 0, std::max(0, w - textWidth));
        if (drawX < lastDrawnRight + kMinGapPx) continue; // would overlap (or crowd) the previous label - skip
        if (_textOutline) {   // a dark outline, as the other texts of this meter get
            p.setPen(QColor(0, 0, 0, 210));
            for (int dx = -1; dx <= 1; ++dx) {
                for (int dy = -1; dy <= 1; ++dy) {
                    if (dx != 0 || dy != 0) p.drawText(drawX + dx, tickTop + 9 + dy, text);
                }
            }
            p.setPen(tickColor);
        }
        p.drawText(drawX, tickTop + 9, text);
        lastDrawnRight = drawX + textWidth;
    }
}

QColor MeterWidget::SampleGradientColor(const QLinearGradient& grad, double t) {
    auto stops = grad.stops();
    if (stops.isEmpty()) return QColor("#4caf7d");
    t = std::clamp(t, 0.0, 1.0);
    if (t <= stops.front().first) return stops.front().second;
    if (t >= stops.back().first) return stops.back().second;
    for (int s = 0; s + 1 < stops.size(); s++) {
        if (t >= stops[s].first && t <= stops[s + 1].first) {
            double span = stops[s + 1].first - stops[s].first;
            double localT = span > 0.0 ? (t - stops[s].first) / span : 0.0;
            const QColor& a = stops[s].second;
            const QColor& b = stops[s + 1].second;
            return QColor::fromRgbF(a.redF() + localT * (b.redF() - a.redF()),
                                     a.greenF() + localT * (b.greenF() - a.greenF()),
                                     a.blueF() + localT * (b.blueF() - a.blueF()));
        }
    }
    return stops.back().second;
}

void MeterWidget::PaintAnalogNeedleStyle(QPainter& p, int w, int gaugeTop, int gaugeHeight, bool showPeakGhost) const {
    // Shallow "eyebrow" arc gauge, sized to actually fit inside this
    // widget's real footprint (gaugeHeight is ~34px in the common 54px-
    // tall placement this widget is used at everywhere in the app). A
    // first version used a dramatic ~220 degree sweep with the pivot
    // placed BELOW the widget - the pivot and most of the arc/needle
    // ended up clipped away by Qt's own widget-bounds clipping, only a
    // fragment of the top of the arc was ever visible (confirmed via a
    // real screenshot). Pivot sits at the BOTTOM of the gauge band and
    // radius equals the full gauge height, so the arc's peak (at 90
    // degrees) just touches gaugeTop - guaranteed to fit by construction,
    // not by eyeballing. This shallow-arc shape is also how many real
    // small analog panel meters actually look, not just a compromise.
    const double pivotX = w / 2.0;
    const double pivotY = gaugeTop + gaugeHeight - 3.0; // leaves room for the pivot dot's own radius below it
    const double radius = std::max(1.0, static_cast<double>(gaugeHeight) - 3.0);
    constexpr double kStartDeg = 150.0; // min, upper-left
    constexpr double kEndDeg = 30.0;    // max, upper-right (sweeps through 90=top)

    const double frac = FillFraction();
    const double needleDeg = kStartDeg + frac * (kEndDeg - kStartDeg);

    // Arc track
    QPen arcPen(QColor("#26282d"), 3);
    arcPen.setCapStyle(Qt::FlatCap);
    p.setPen(arcPen);
    p.setBrush(Qt::NoBrush);
    QRectF arcRect(pivotX - radius, pivotY - radius, radius * 2, radius * 2);
    p.drawArc(arcRect, static_cast<int>(kEndDeg * 16), static_cast<int>((kStartDeg - kEndDeg) * 16));
    if (TronLook(_kind)) {
        const QColor tone = SampleGradientColor(GetMeterGradient(w), frac);
        DrawTronArcGrid(p, arcRect, 3, kStartDeg, kStartDeg - kEndDeg);
        DrawTronArcGlow(p, arcRect, 3, frac > 0.001 ? frac : 0.0, [tone](double) { return tone; }, kStartDeg, kStartDeg - kEndDeg);
    }

    // Colored zone arc (thin, just inside the track), colored by the
    // CURRENT reading so it shifts green->amber->red as the needle
    // sweeps - same gradient the bar/LED styles use, for a consistent
    // "how hot is this reading" color across all three styles.
    if (frac > 0.001) {
        QPen zonePen(SampleGradientColor(GetMeterGradient(w), frac), 3);
        zonePen.setCapStyle(Qt::FlatCap);
        p.setPen(zonePen);
        p.drawArc(arcRect, static_cast<int>(kStartDeg * 16), static_cast<int>(-frac * (kStartDeg - kEndDeg) * 16));
    }

    // Min/max end-cap labels only (the live value is already shown at
    // top-right by the shared label row above) - a per-tick label ring
    // like the bar style's doesn't fit this shallow an arc without
    // colliding with either the value row above or the widget's own
    // bottom edge, so this style trades tick density for guaranteed fit.
    p.setPen(QColor("#7a7a7e"));
    const QFontMetrics tickMetrics = p.fontMetrics();
    for (double deg : {kStartDeg, kEndDeg}) {
        const double rad = deg * M_PI / 180.0;
        const double value = deg == kStartDeg ? _min : _max;
        QString text = FormatValue(value);
        int textW = tickMetrics.horizontalAdvance(text);
        const double labelR = radius + 3;
        double labelX = pivotX + labelR * std::cos(rad) - (deg == kStartDeg ? textW : 0);
        QPointF labelPos(std::clamp(labelX, 0.0, static_cast<double>(w - textW)), pivotY - labelR * std::sin(rad) + 4);
        p.drawText(labelPos, text);
    }

    const double needleLen = radius - 3;

    // Peak-hold ghost needle, drawn BEFORE the real needle so the real one
    // is always on top when they coincide - thinner and dimmer, frozen at
    // the peak then falling back, same decay this widget's Peak-Hold Bar
    // style uses.
    if (showPeakGhost) {
        const double peakFrac = PeakFillFraction();
        if (peakFrac > frac + 0.005) {
            const double ghostDeg = kStartDeg + peakFrac * (kEndDeg - kStartDeg);
            const double ghostRad = ghostDeg * M_PI / 180.0;
            QPointF ghostTip(pivotX + needleLen * std::cos(ghostRad), pivotY - needleLen * std::sin(ghostRad));
            p.setPen(QPen(QColor(255, 255, 255, 140), 2));
            p.drawLine(QPointF(pivotX, pivotY - 1), ghostTip);
        }
    }

    // Needle
    const double needleRad = needleDeg * M_PI / 180.0;
    QPointF tip(pivotX + needleLen * std::cos(needleRad), pivotY - needleLen * std::sin(needleRad));
    p.setPen(QPen(QColor("#d94f3f"), 2));
    p.drawLine(QPointF(pivotX, pivotY - 1), tip);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor("#d94f3f"));
    p.drawEllipse(QPointF(pivotX, pivotY - 1), 3.0, 3.0);
}

void MeterWidget::PaintLedSegmentsStyle(QPainter& p, int w, int gaugeTop, int /*gaugeHeight*/) const {
    // Discrete lit/unlit LED bargraph, classic equalizer/VU-meter look -
    // same gradient the bar style uses so a given reading is still the
    // same color across styles, just quantized into blocks instead of a
    // smooth fill.
    constexpr int kSegmentCount = 20;
    constexpr int kGapPx = 2;
    const int trackHeight = 12;
    const double segWidth = (w - kGapPx * (kSegmentCount - 1)) / static_cast<double>(kSegmentCount);
    const double frac = FillFraction();
    const int litCount = static_cast<int>(std::round(frac * kSegmentCount));

    QLinearGradient grad = GetMeterGradient(w);
    if (TronLook(_kind)) {
        DrawTronGrid(p, QRectF(0, gaugeTop - 3, w, trackHeight + 6));
        if (litCount > 0) DrawTronGlow(p, QRectF(0, gaugeTop, litCount * (segWidth + kGapPx) - kGapPx, trackHeight), grad);
    }
    p.setPen(Qt::NoPen);
    for (int i = 0; i < kSegmentCount; i++) {
        const double x = i * (segWidth + kGapPx);
        QRectF seg(x, gaugeTop, segWidth, trackHeight);
        if (i < litCount) {
            const double centerFrac = (i + 0.5) / kSegmentCount;
            p.setBrush(SampleGradientColor(grad, centerFrac));
        } else {
            p.setBrush(QColor("#1a1b1f"));
        }
        p.drawRoundedRect(seg, 2, 2);
    }

    PaintScaleTicks(p, w, gaugeTop + trackHeight + 4);
}

void MeterWidget::PaintDotRowStyle(QPainter& p, int w, int gaugeTop, int /*gaugeHeight*/) const {
    // Round-dot bargraph - same lit/unlit-by-threshold approach as LED
    // Segments, just circles instead of rounded rects for a more "retro
    // digital multimeter" read. Fewer, larger dots than the LED style's
    // 20 segments so they stay clearly round rather than looking like
    // squashed ovals at typical meter widths.
    constexpr int kDotCount = 15;
    constexpr int kGapPx = 3;
    const int trackHeight = 12;
    const double dotDiameter = std::min(static_cast<double>(trackHeight), (w - kGapPx * (kDotCount - 1)) / static_cast<double>(kDotCount));
    const double stepX = (w - dotDiameter) / static_cast<double>(std::max(1, kDotCount - 1));
    const double frac = FillFraction();
    const int litCount = static_cast<int>(std::round(frac * kDotCount));

    QLinearGradient grad = GetMeterGradient(w);
    if (TronLook(_kind)) {
        DrawTronGrid(p, QRectF(0, gaugeTop - 3, w, trackHeight + 6));
        if (litCount > 0)
            DrawTronGlow(p, QRectF(0, gaugeTop + (trackHeight - dotDiameter) / 2.0, (litCount - 1) * stepX + dotDiameter, dotDiameter), grad);
    }
    p.setPen(Qt::NoPen);
    for (int i = 0; i < kDotCount; i++) {
        const double cx = i * stepX + dotDiameter / 2.0;
        const double cy = gaugeTop + trackHeight / 2.0;
        if (i < litCount) {
            const double centerFrac = (i + 0.5) / kDotCount;
            p.setBrush(SampleGradientColor(grad, centerFrac));
        } else {
            p.setBrush(QColor("#1a1b1f"));
        }
        p.drawEllipse(QPointF(cx, cy), dotDiameter / 2.0, dotDiameter / 2.0);
    }

    PaintScaleTicks(p, w, gaugeTop + trackHeight + 4);
}

} // namespace hl2::gui
