#include "cross_needle_meter.hpp"

#include "cross_needle_math.hpp"
#include "window_placement.hpp"

#include <QColorDialog>
#include <QContextMenuEvent>
#include <QDateTime>
#include <QIcon>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPointer>
#include <QSettings>
#include <QTimer>
#include <QActionGroup>

#include <limits>
#include <numbers>

namespace hl2::gui {
namespace {

constexpr double kZeroDeg = 178.0;   // forward needle at zero, measured anticlockwise from east
constexpr double kFullDeg = 105.0;   // and at full scale; the reflected needle is its mirror image

struct Face {
    QPointF forwardPivot, reflectedPivot;
    double radius = 0.0;
    double baseY = 0.0;
};

QPointF Direction(double degrees) {
    const double a = degrees * std::numbers::pi / 180.0;
    return {std::cos(a), -std::sin(a)};
}

double ForwardAngle(double deflection) { return kZeroDeg + (kFullDeg - kZeroDeg) * deflection; }
double ReflectedAngle(double deflection) { return 180.0 - ForwardAngle(deflection); }

/// Where the two needle lines meet for these deflections; false when they do not meet on the face.
bool Crossing(const Face& face, double forward, double reflected, QPointF* out) {
    const QPointF a = Direction(ForwardAngle(forward)), b = Direction(ReflectedAngle(reflected));
    const QPointF between = face.reflectedPivot - face.forwardPivot;
    const double cross = a.x() * b.y() - a.y() * b.x();
    if (std::abs(cross) < 1e-9) return false;
    const double alongA = (between.x() * b.y() - between.y() * b.x()) / cross;
    if (alongA < 0.0 || alongA > face.radius) return false;
    *out = face.forwardPivot + a * alongA;
    return out->y() <= face.baseY + 0.5;
}

std::function<CrossNeedlePower()>& Source() {
    static std::function<CrossNeedlePower()> source;
    return source;
}

struct ColourChoice {
    const char* key;
    const char* name;
};
constexpr ColourChoice kColours[] = {{"face", "Face"},                  {"lettering", "Scales and figures"},      {"curves", "SWR curves"},
                                     {"forwardNeedle", "Forward needle"}, {"reflectedNeedle", "Reflected needle"}, {"bar", "Bottom bar"},
                                     {"barText", "Bottom bar writing"}};
constexpr int kColourCount = static_cast<int>(std::size(kColours));

struct Preset {
    const char* name;
    const char* colours[kColourCount];   // in the order above
};
constexpr Preset kPresets[] = {
    {"White face", {"#eef0ee", "#14161a", "#9a3a2a", "#c01808", "#c01808", "#2a3038", "#eef0f4"}},
    {"Black face", {"#14161a", "#e8ecf2", "#c07850", "#ff4a30", "#ffc040", "#05070a", "#e8ecf2"}},
    {"Blue face", {"#2a5c8c", "#f2f6ff", "#ffd890", "#ffffff", "#ffd040", "#0c1a2a", "#e8f0ff"}},
    {"Green face", {"#3f7a58", "#f0fff4", "#ffe0a0", "#ffffff", "#ffd040", "#0e2016", "#e8ffe8"}},
};

void Written(QPainter& p, const QRectF& r, const QString& text, bool shadow) {
    if (shadow) {
        const QPen pen = p.pen();
        p.setPen(QColor(0, 0, 0, 200));
        p.drawText(r.translated(1, 1), Qt::AlignCenter, text);
        p.setPen(pen);
    }
    p.drawText(r, Qt::AlignCenter, text);
}

} // namespace

void SetCrossNeedleSource(std::function<CrossNeedlePower()> source) { Source() = std::move(source); }

CrossNeedleMeter::CrossNeedleMeter(QWidget* parent, bool hud) : QWidget(parent, hud ? Qt::Widget : Qt::Window), _hud(hud) {
    setToolTip("<qt>Left scale: forward power. Right scale: reflected power. Read the SWR from the curve where the two needles cross. "
               "Right-click for the range, what is drawn and the colours.</qt>");
    LoadLook();
    if (!hud) {
        setWindowTitle("Transmission One SDR Power and SWR");
        setMinimumSize(320, 270);
        resize(440, 370);
        const QByteArray geometry = QSettings().value("crossNeedle/geometry").toByteArray();
        if (!geometry.isEmpty()) restoreGeometry(geometry);
        hl2::gui::KeepOnAScreen(this);
    }
    _timer = new QTimer(this);
    _timer->setInterval(100);
    connect(_timer, &QTimer::timeout, this, [this] {
        if (!Source()) return;
        const CrossNeedlePower power = Source()();
        SetReading(power.forwardW, power.swr);
    });
}

QString CrossNeedleMeter::Key(const char* name) const { return QString(_hud ? "crossNeedleHud/" : "crossNeedle/") + name; }
bool CrossNeedleMeter::Option(const char* name, bool otherwise) const {
    const QVariant saved = _look.value(QString::fromLatin1(name));
    return saved.isValid() ? saved.toBool() : otherwise;
}

// The meter is painted ten times a second: it reads its saved options here, when it is made, shown or changed, and not on every paint.
void CrossNeedleMeter::LoadLook() {
    const QSettings settings;
    _look.clear();
    for (const char* name : {"range", "curves", "figures", "face", "glow"}) _look.insert(QString::fromLatin1(name), settings.value(Key(name)));
    for (const ColourChoice& colour : kColours) {
        const QString name = QString("colour/") + colour.key;
        _look.insert(name, settings.value(Key(name.toLatin1().constData())));
    }
}

QColor CrossNeedleMeter::ColourNow(Colour which) const {
    const int i = static_cast<int>(which);
    const QColor saved(_look.value(QString("colour/") + kColours[i].key).toString());
    if (saved.isValid()) return saved;
    const bool bare = _hud && !Option("face", false);   // over the spectrum the writing has to be light
    switch (which) {
    case Colour::Face: return QColor(222, 160, 70);
    case Colour::Lettering: return bare ? QColor(236, 242, 250) : QColor(30, 26, 22);
    case Colour::Curves: return bare ? QColor(255, 165, 110) : QColor(120, 40, 30);
    case Colour::ForwardNeedle:
    case Colour::ReflectedNeedle: return bare ? QColor(255, 75, 55) : QColor(150, 20, 10);
    case Colour::Bar: return QColor(28, 32, 40);
    case Colour::BarText: return QColor(230, 232, 238);
    }
    return Qt::white;
}

void CrossNeedleMeter::SetColour(Colour which, const QColor& colour) {
    const QString key = Key("colour/") + kColours[static_cast<int>(which)].key;
    if (colour.isValid()) QSettings().setValue(key, colour.name());
    else QSettings().remove(key);
    LoadLook();
    update();
}

void CrossNeedleMeter::FillMenu(QMenu& menu) {
    menu.setToolTipsVisible(true);
    QMenu* ranges = menu.addMenu("Power range");
    ranges->setToolTipsVisible(true);
    ranges->setToolTip("The full-scale power of the forward needle. Follow the power picks 20, 200 or 2000 W by itself and drops back after three quiet seconds; a fixed range stays put.");
    auto* group = new QActionGroup(ranges);
    const int chosen = _look.value("range").toInt();
    for (int watts : {0, 20, 200, 2000}) {
        QAction* action = ranges->addAction(watts == 0 ? QString("Follow the power") : QString("%1 W").arg(watts));
        action->setCheckable(true);
        action->setChecked(watts == chosen);
        action->setToolTip(watts == 0 ? "The range follows the power sent: 20, 200 or 2000 W." : QString("Full scale is %1 W, whatever power is sent.").arg(watts));
        group->addAction(action);
        connect(action, &QAction::triggered, this, [this, watts] {
            QSettings().setValue(Key("range"), watts);
            LoadLook();
            _rangeNeededMs = 0;   // take it at the next reading, without the three-second wait
            update();
        });
    }
    const auto toggle = [this, &menu](const QString& text, const char* name, bool otherwise, const QString& tip) {
        QAction* action = menu.addAction(text);
        action->setCheckable(true);
        action->setChecked(Option(name, otherwise));
        action->setToolTip(tip);
        connect(action, &QAction::triggered, this, [this, name](bool on) {
            QSettings().setValue(Key(name), on);
            LoadLook();
            update();
        });
    };
    toggle("SWR curves", "curves", true, "Draws the curved lines of equal SWR across the face. Where the two needles cross tells the SWR.");
    toggle("Power and SWR in figures", "figures", true, "Writes the SWR and the forward and reflected power as numbers in the bar at the bottom.");
    if (_hud) toggle("Show the meter face", "face", false, "Off: only the needles and writing show over the spectrum. On: the meter face is drawn behind them.");
    else toggle("Lamp glow", "glow", true, "A warm light fading out from the middle of the face. Off gives a flat face colour.");

    QMenu* colours = menu.addMenu("Colours");
    colours->setToolTipsVisible(true);
    colours->setToolTip("The colour of each part of the meter, or a ready-made set. This look is kept apart for the window and the HUD.");
    for (int i = 0; i < kColourCount; ++i) {
        const auto which = static_cast<Colour>(i);
        QPixmap swatch(14, 14);
        swatch.fill(ColourNow(which));
        QAction* action = colours->addAction(QIcon(swatch), QString::fromLatin1(kColours[i].name) + "...");
        action->setToolTip(QString("Pick the colour of: %1.").arg(QString::fromLatin1(kColours[i].name).toLower()));
        connect(action, &QAction::triggered, this, [this, which, i] {
            const Colour one = which;
            QColorDialog dialog(ColourNow(one));
            dialog.setWindowTitle(QString("Meter colour: ") + kColours[i].name);
            dialog.setWindowFlag(Qt::WindowStaysOnTopHint);   // a HUD stays on top, and must not cover it
            const QPointer<CrossNeedleMeter> self(this);   // a HUD may be rebuilt while the dialog is open
            if (dialog.exec() == QDialog::Accepted && self) self->SetColour(one, dialog.selectedColor());
        });
    }
    colours->addSeparator();
    for (const Preset& preset : kPresets) {
        QAction* set = colours->addAction(preset.name);
        set->setToolTip("Sets every colour of the meter to this ready-made set.");
        connect(set, &QAction::triggered, this, [this, &preset] {
            for (int i = 0; i < kColourCount; ++i) SetColour(static_cast<Colour>(i), QColor(preset.colours[i]));
            if (_hud) QSettings().setValue(Key("face"), true);   // a face preset is meant to be seen
            LoadLook();
            update();
        });
    }
    QAction* builtIn = colours->addAction(_hud ? "Built-in colours" : "Warm lamp (built-in)");
    builtIn->setToolTip("Puts every colour back to the one the program came with.");
    connect(builtIn, &QAction::triggered, this, [this] {
        for (int i = 0; i < kColourCount; ++i) SetColour(static_cast<Colour>(i), {});
    });
}

void CrossNeedleMeter::contextMenuEvent(QContextMenuEvent* event) {
    QMenu menu(this);
    FillMenu(menu);
    if (extraMenu) extraMenu(menu);
    menu.exec(event->globalPos());
}

void CrossNeedleMeter::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    LoadLook();
    _timer->start();
}

void CrossNeedleMeter::hideEvent(QHideEvent* event) {
    _timer->stop();
    if (!_hud) QSettings().setValue("crossNeedle/geometry", saveGeometry());
    QWidget::hideEvent(event);
}

void CrossNeedleMeter::SetReading(double forwardW, double swr) {
    const double forward = std::max(0.0, forwardW);
    const double reflected = forward > 0.0 ? ReflectedFromSwr(forward, swr) : 0.0;
    const int fixed = _look.value("range").toInt();
    const double wanted = fixed > 0 ? fixed : CrossNeedleRangeFor(forward);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    double range = _rangeW;
    if (wanted >= range || fixed > 0) {
        range = wanted;
        _rangeNeededMs = now;
    } else if (now - _rangeNeededMs > 3000) {
        range = wanted;
    }
    if (forward == _forwardW && reflected == _reflectedW && range == _rangeW) return;
    _forwardW = forward;
    _reflectedW = reflected;
    _rangeW = range;
    update();
}

void CrossNeedleMeter::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const bool faced = !_hud || Option("face", false);
    const bool shadow = !faced;
    const bool figures = Option("figures", true);
    const double bar = figures ? 30.0 : 6.0;
    Face face;
    face.baseY = height() - bar;
    face.radius = std::min(width() * 0.74, (face.baseY - 30.0) / 0.97);
    face.forwardPivot = {width() / 2.0 + face.radius * 0.40, face.baseY};
    face.reflectedPivot = {width() / 2.0 - face.radius * 0.40, face.baseY};

    if (faced) {
        const QColor base = ColourNow(Colour::Face);
        const bool builtIn = base == QColor(222, 160, 70);
        QBrush brush(base);
        if (_hud || Option("glow", true)) {
            QRadialGradient lamp(QPointF(width() / 2.0, face.baseY), std::max(width(), height()) * 0.75);
            lamp.setColorAt(0.0, builtIn ? QColor(255, 236, 170) : base.lighter(135));
            lamp.setColorAt(0.55, base);
            lamp.setColorAt(1.0, builtIn ? QColor(95, 72, 48) : base.darker(200));
            brush = lamp;
        }
        p.fillRect(QRectF(0, 0, width(), face.baseY), brush);
    }

    const QColor ink = ColourNow(Colour::Lettering);
    QColor curveColour = ColourNow(Colour::Curves);
    curveColour.setAlpha(190);
    QFont font = p.font();
    font.setPixelSize(std::max(9, static_cast<int>(face.radius / 28.0)));
    font.setBold(true);
    p.setFont(font);
    p.setClipRect(QRectF(0, 0, width(), face.baseY));

    // SWR curves: each is every place the needles cross at that SWR.
    const double reflectedFull = _rangeW * kCrossNeedleReflectedShare;
    constexpr double kInfinite = std::numeric_limits<double>::infinity();
    const bool curves = Option("curves", true);
    for (double swr : {1.1, 1.2, 1.3, 1.4, 1.5, 1.7, 2.0, 2.5, 3.0, 4.0, 8.0, kInfinite}) {
        QPainterPath curve;
        QPointF end;
        bool started = false;
        for (int i = 1; i <= 200; ++i) {
            const double forward = _rangeW * (i / 200.0) * (i / 200.0);
            const double reflected = std::isinf(swr) ? ReflectedAtInfiniteSwr(forward) : ReflectedFromSwr(forward, swr);
            if (reflected > reflectedFull) break;
            QPointF at;
            if (!Crossing(face, CrossNeedleDeflection(forward, _rangeW), CrossNeedleDeflection(reflected, reflectedFull), &at)) continue;
            if (started) curve.lineTo(at); else curve.moveTo(at);
            started = true;
            end = at;
        }
        if (!curves) continue;
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(curveColour, 1.0));
        p.drawPath(curve);
        if (started) {
            p.setPen(ink);
            Written(p, QRectF(end.x() - 30, end.y() - 17, 60, 18), std::isinf(swr) ? QString::fromUtf8("\xE2\x88\x9E") : QString::number(swr), shadow);
        }
    }

    // The two scales.
    const auto scale = [&](const QPointF& pivot, bool mirrored, double full, const QString& title) {
        p.setPen(QPen(ink, 1.6));
        const QRectF circle(pivot.x() - face.radius, pivot.y() - face.radius, face.radius * 2, face.radius * 2);
        const double from = mirrored ? 180.0 - kZeroDeg : kFullDeg, sweep = kZeroDeg - kFullDeg;
        p.drawArc(circle, static_cast<int>(from * 16), static_cast<int>(sweep * 16));
        for (double share : {0.0, 0.05, 0.1, 0.15, 0.2, 0.25, 0.3, 0.35, 0.4, 0.5, 0.6, 1.0}) {
            const double deflection = std::sqrt(share);
            const QPointF d = Direction(mirrored ? ReflectedAngle(deflection) : ForwardAngle(deflection));
            p.drawLine(pivot + d * face.radius, pivot + d * (face.radius + 6));
            const QPointF at = pivot + d * (face.radius + 15);
            Written(p, QRectF(at.x() - 30, at.y() - 9, 60, 18), QString::number(share * full, 'g', 4), shadow);
        }
        const double middle = mirrored ? ReflectedAngle(0.45) : ForwardAngle(0.45);
        p.save();
        p.translate(pivot + Direction(middle) * (face.radius + 30));
        p.rotate(90.0 - middle);
        Written(p, QRectF(-100, -9, 200, 18), title, shadow);
        p.restore();
    };
    scale(face.forwardPivot, false, _rangeW, "FORWARD (W)");
    scale(face.reflectedPivot, true, reflectedFull, "REFLECTED (W)");

    // Needles.
    const auto needle = [&](const QPointF& pivot, double degrees, const QColor& colour) {
        const QPointF tip = pivot + Direction(degrees) * (face.radius + 4);
        if (shadow) {
            p.setPen(QPen(QColor(0, 0, 0, 180), 4.2, Qt::SolidLine, Qt::RoundCap));
            p.drawLine(pivot, tip);
        }
        p.setPen(QPen(colour, 2.2, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(pivot, tip);
    };
    needle(face.forwardPivot, ForwardAngle(CrossNeedleDeflection(_forwardW, _rangeW)), ColourNow(Colour::ForwardNeedle));
    needle(face.reflectedPivot, ReflectedAngle(CrossNeedleDeflection(_reflectedW, reflectedFull)), ColourNow(Colour::ReflectedNeedle));

    p.setClipping(false);
    if (!figures) return;
    const QRectF foot(0, face.baseY, width(), bar);
    if (faced) p.fillRect(foot, ColourNow(Colour::Bar));
    p.setPen(faced ? ColourNow(Colour::BarText) : ink);
    QString text = "SWR";
    if (_forwardW > 0.0) {
        const double k = std::sqrt(std::clamp(_reflectedW / _forwardW, 0.0, 1.0));
        text = QString("SWR %1    %2 W forward    %3 W reflected")
                   .arg(k < 0.999 ? QString::number((1.0 + k) / (1.0 - k), 'f', 2) : QString::fromUtf8("\xE2\x88\x9E"))
                   .arg(_forwardW, 0, 'f', 1)
                   .arg(_reflectedW, 0, 'f', 1);
    }
    Written(p, foot, text, shadow);
}

} // namespace hl2::gui
