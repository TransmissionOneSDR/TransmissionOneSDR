#include "amp_board.hpp"
#include "meter_gradients.hpp"
#include "after_resize_drag.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include <QAction>
#include <QActionGroup>
#include <QCursor>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QElapsedTimer>
#include <QSettings>
#include <QTimer>

namespace hl2::gui {

namespace {
const QColor kText(235, 244, 255), kDim(160, 178, 194), kGreen(40, 190, 135), kBlue(55, 138, 221), kRed(235, 90, 70), kAmber(255, 190, 70);
constexpr std::array<const char*, 9> kBands = {"160m", "80m", "40m", "30m", "20m", "17m", "15m", "12m", "10m"};

double Fraction(double v, double lo, double hi) { return std::clamp((v - lo) / (hi - lo), 0.0, 1.0); }

void Text(QPainter& p, const QRectF& r, int flags, const QString& text, const QColor& color, int px, bool shadow = true) {
    QFont f = p.font();
    f.setPixelSize(px);
    f.setBold(true);
    // Shrunk to fit, so that long warnings are not cut off.
    while (px > 8 && !(flags & Qt::TextWordWrap) && QFontMetrics(f).horizontalAdvance(text) > r.width()) f.setPixelSize(--px);
    while (px > 8 && (flags & Qt::TextWordWrap) && QFontMetrics(f).boundingRect(r.toRect(), flags, text).height() > r.height()) f.setPixelSize(--px);
    p.setFont(f);
    if (shadow) {
        p.setPen(QColor(0, 0, 0, 190));
        p.drawText(r.translated(1, 1), flags, text);
    }
    p.setPen(color);
    p.drawText(r, flags, text);
}

struct Painter {
    QPainter& p;
    const HudAmplifierState& s;
    std::vector<AmpBoard::Button> buttons;

    // A button. Dimmed and dead while it cannot be used.
    void Button(const QRectF& r, const QString& text, int action, bool lit, const QColor& litColor, bool enabled, int px = 13) {
        p.setPen(QPen(enabled ? QColor(255, 255, 255, 120) : QColor(255, 255, 255, 45), 1));
        p.setBrush(lit && enabled ? litColor : QColor(20, 30, 40, 150));
        p.drawRoundedRect(r, 5, 5);
        p.setBrush(Qt::NoBrush);
        Text(p, r.adjusted(3, 0, -3, 0), Qt::AlignCenter, text, !enabled ? QColor(150, 160, 170) : lit ? QColor(10, 20, 20) : kText, px, !lit);
        if (enabled) buttons.push_back({r, action});
    }
    void OperateButton(const QRectF& r, int px = 14) {
        Button(r, s.tx ? "TRANSMITTING" : s.operate ? "OPERATE" : "STANDBY", AmpBoard::Operate, s.operate, s.tx ? kRed : kGreen, s.connected, px);
    }
    void FollowButton(const QRectF& r) { Button(r, s.follow ? "Follow radio: on" : "Follow radio: off", AmpBoard::Follow, s.follow, kAmber, true, 12); }
    void ClearButton(const QRectF& r) { Button(r, "Clear alarms", AmpBoard::Clear, false, kAmber, s.connected, 12); }
    QString BandName() const { return s.connected && s.band >= 1 && s.band <= 9 ? QString::fromLatin1(kBands[static_cast<size_t>(s.band - 1)]) : QString("-"); }
    QString GainName() const { return s.connected && s.gain >= 1 ? QString::number(s.gain) : QString("-"); }
    QString Watts() const { return s.connected ? QString("%1 W").arg(std::lround(s.forwardWatts)) : QString("-"); }
    QString Swr() const { return s.connected ? QString::number(s.swr, 'f', 1) : QString("-"); }
    QString Temp() const { return s.connected && s.temperatureC > -900 ? QString("%1 C").arg(std::lround(s.temperatureC)) : QString("-"); }
    QColor SwrColor() const { return s.swr > 2.0 ? kRed : s.swr > 1.6 ? kAmber : kBlue; }
    QColor TempColor() const { return s.temperatureC > 65 ? kRed : s.temperatureC > 55 ? kAmber : kBlue; }
    void Bar(const QRectF& track, double fraction, MeterKind kind, double lo, double hi) {
        p.fillRect(track, QColor(255, 255, 255, 35));
        if (s.connected) FillMeterBar(p, track, fraction, kind, lo, hi);
    }

    void FrontPanel() {
        Text(p, QRectF(10, 8, 190, 32), Qt::AlignLeft | Qt::AlignVCenter, s.connected ? s.frequency : QString("Not connected"), kText, 18);
        OperateButton(QRectF(206, 10, 114, 30));
        const auto row = [&](double y, const char* name, double v, MeterKind kind, double lo, double hi, const QString& value) {
            Text(p, QRectF(10, y, 58, 18), Qt::AlignLeft | Qt::AlignVCenter, name, kDim, 12);
            Bar(QRectF(70, y + 3, 184, 12), Fraction(v, lo, hi), kind, lo, hi);
            Text(p, QRectF(258, y, 62, 18), Qt::AlignRight | Qt::AlignVCenter, value, kText, 13);
        };
        row(52, "Power", s.forwardWatts, MeterKind::Power, 0, 200, Watts());
        row(76, "SWR", s.swr, MeterKind::Swr, 1, 3, Swr());
        row(100, "Temp", s.temperatureC, MeterKind::Temperature, 20, 80, Temp());
        Text(p, QRectF(10, 124, 310, 18), Qt::AlignLeft, s.connected ? s.extras : QString(), kDim, 12);
        for (int i = 0; i < 9; ++i)
            Button(QRectF(10 + (i % 5) * 62.0, 148 + (i / 5) * 32.0, 58, 28), kBands[static_cast<size_t>(i)], AmpBoard::Band + i + 1, s.band == i + 1, kAmber,
                   s.connected, 12);
        Text(p, QRectF(10, 218, 40, 28), Qt::AlignLeft | Qt::AlignVCenter, "Gain", kDim, 12);
        for (int i = 0; i < 4; ++i) Button(QRectF(52 + i * 44.0, 218, 40, 28), QString::number(i + 1), AmpBoard::Gain + i + 1, s.gain == i + 1, kAmber, s.connected);
        ClearButton(QRectF(232, 218, 88, 28));
        FollowButton(QRectF(10, 252, 122, 28));
        // Beside the button, not under it, so that the panel ends at the last row.
        Text(p, QRectF(138, 248, 182, 38), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextWordWrap, s.followWarning, kAmber, 11);
    }

    void Dial() {
        const QPointF c(165, 142);
        const QRectF arc(c.x() - 118, c.y() - 118, 236, 236);
        const double f = s.connected ? Fraction(s.forwardWatts, 0, 200) : 0.0;
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(255, 255, 255, 40), 16, Qt::SolidLine, Qt::FlatCap));
        p.drawArc(arc, 0, 180 * 16);
        DrawMeterArc(p, arc, 16, f, MeterKind::Power, 0, 200);
        const auto at = [&](double fraction, double radius) {
            const double a = 3.14159265358979 * (1.0 - fraction);
            return QPointF(c.x() + radius * std::cos(a), c.y() - radius * std::sin(a));
        };
        for (int w = 0; w <= 200; w += 50) {
            const QPointF m = at(w / 200.0, 94);
            Text(p, QRectF(m.x() - 18, m.y() - 8, 36, 16), Qt::AlignCenter, QString::number(w), kDim, 11);
        }
        p.setPen(QPen(kText, 3, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(c, at(f, 108));
        p.setBrush(kText);
        p.drawEllipse(c, 5, 5);
        Text(p, QRectF(0, 150, 330, 34), Qt::AlignCenter, Watts(), kText, 30);
        Text(p, QRectF(10, 190, 100, 18), Qt::AlignLeft, "SWR " + Swr(), s.connected && s.swr > 1.6 ? SwrColor() : kText, 13);
        Text(p, QRectF(115, 190, 100, 18), Qt::AlignHCenter, Temp(), s.connected && s.temperatureC > 55 ? TempColor() : kText, 13);
        Text(p, QRectF(220, 190, 100, 18), Qt::AlignRight, s.connected ? s.current : QString("-"), kText, 13);
        OperateButton(QRectF(10, 214, 150, 32));
        Button(QRectF(170, 214, 150, 32), "Band " + BandName() + "  ▾", AmpBoard::BandMenu, false, kAmber, s.connected);
        Button(QRectF(10, 252, 96, 28), "Gain " + GainName() + "  ▾", AmpBoard::GainMenu, false, kAmber, s.connected, 12);
        FollowButton(QRectF(112, 252, 116, 28));
        ClearButton(QRectF(234, 252, 86, 28));
        Text(p, QRectF(10, 284, 310, 34), Qt::AlignLeft | Qt::TextWordWrap, s.followWarning, kAmber, 11);
    }

    void Strip() {
        OperateButton(QRectF(8, 12, 110, 52), 13);
        const auto reading = [&](double x, double w, const QString& value, const char* name, const QColor& c) {
            Text(p, QRectF(x, 10, w, 36), Qt::AlignCenter, value, c, 26);
            Text(p, QRectF(x, 46, w, 18), Qt::AlignCenter, name, kDim, 12);
        };
        reading(126, 112, Watts(), "Power", kText);
        reading(240, 76, Swr(), "SWR", s.connected && s.swr > 1.6 ? SwrColor() : kText);
        reading(318, 86, Temp(), "Temp", s.connected && s.temperatureC > 55 ? TempColor() : kText);
        Button(QRectF(412, 12, 118, 52), BandName() + "  ▾", AmpBoard::BandMenu, false, kAmber, s.connected, 18);
        Button(QRectF(538, 12, 114, 52), "Gain " + GainName() + "  ▾", AmpBoard::GainMenu, false, kAmber, s.connected);
        Text(p, QRectF(8, 68, 644, 18), Qt::AlignCenter, !s.connected ? QString("Not connected") : s.followWarning, s.followWarning.isEmpty() ? kDim : kAmber, 12);
    }

    void Safety(double peakWatts) {
        const bool highSwr = s.connected && s.swr > 2.0;
        const bool hot = s.connected && s.temperatureC > 65;
        const QColor tone = !s.connected ? QColor(130, 140, 150) : (highSwr || hot) ? kRed : !s.followWarning.isEmpty() ? kAmber : kGreen;
        const QString message = !s.connected ? QString("Amplifier not connected.")
                                : highSwr    ? QString("High SWR (%1). Check the antenna before transmitting again.").arg(Swr())
                                : hot        ? QString("The amplifier is hot (%1). Let it cool.").arg(Temp())
                                : !s.followWarning.isEmpty()
                                    ? s.followWarning
                                    : QString("All well. Amplifier in %1 on %2.").arg(s.operate ? "operate" : "standby", BandName());
        p.setPen(Qt::NoPen);
        p.setBrush(tone);
        p.drawRoundedRect(QRectF(8, 8, 644, 34), 5, 5);
        Text(p, QRectF(18, 8, 624, 34), Qt::AlignLeft | Qt::AlignVCenter, message, QColor(10, 20, 20), 14, false);
        // Each bar has its safe, amber and red parts drawn faintly, with the live level over them.
        const auto zoned = [&](double y, const char* name, double value, double lo, double hi, MeterKind kind, const QString& text) {
            Text(p, QRectF(10, y, 100, 18), Qt::AlignLeft | Qt::AlignVCenter, name, kDim, 13);
            const QRectF t(112, y + 3, 390, 13);
            const auto x = [&](double v) { return t.left() + Fraction(v, lo, hi) * t.width(); };
            p.setOpacity(0.5);
            FillMeterBar(p, t, 1.0, kind, lo, hi);
            p.setOpacity(1.0);
            if (s.connected) p.fillRect(QRectF(x(value) - 2, t.top() - 3, 5, t.height() + 6), kText);
            Text(p, QRectF(510, y, 142, 18), Qt::AlignRight | Qt::AlignVCenter, text, kText, 13);
        };
        zoned(52, "Power", s.forwardWatts, 0, 200, MeterKind::Power, s.connected ? QString("%1, peak %2").arg(Watts()).arg(std::lround(peakWatts)) : QString("-"));
        zoned(78, "SWR", s.swr, 1, 3, MeterKind::Swr, Swr());
        zoned(104, "Temperature", s.temperatureC, 20, 80, MeterKind::Temperature, Temp());
        Text(p, QRectF(10, 128, 640, 18), Qt::AlignLeft, s.connected ? s.extras : QString(), kDim, 12);
        OperateButton(QRectF(8, 152, 130, 36));
        Button(QRectF(146, 152, 120, 36), "Band " + BandName() + "  ▾", AmpBoard::BandMenu, false, kAmber, s.connected);
        Button(QRectF(274, 152, 100, 36), "Gain " + GainName() + "  ▾", AmpBoard::GainMenu, false, kAmber, s.connected);
        FollowButton(QRectF(382, 152, 140, 36));
        ClearButton(QRectF(530, 152, 122, 36));
    }
};
} // namespace

// Asked several times by every board on every 100 ms picture, so the registry is read at most every 300 ms. A change made here
// (the layout menu) is forgotten at once; one made by a look preset shows within 0.3 s.
static QElapsedTimer& AmpLookAge() {
    static QElapsedTimer age;
    return age;
}
static int& AmpLookCached() {
    static int look = 4;
    return look;
}
AmpLook SavedAmpLook() {
    QElapsedTimer& age = AmpLookAge();
    if (!age.isValid() || age.elapsed() > 300) {
        AmpLookCached() = std::clamp(QSettings().value("amplifier/look", 4).toInt(), 0, 4);
        age.start();
    }
    return static_cast<AmpLook>(AmpLookCached());
}

void AddAmpLookMenu(QMenu& menu, std::function<void()> changed) {
    auto* looks = menu.addMenu("Amplifier layout");
    looks->setToolTipsVisible(true);
    auto* group = new QActionGroup(looks);
    const char* names[] = {"Classic", "Front panel", "Power dial", "Compact strip", "Safety first"};
    const char* tips[] = {"The panel as it was.", "Operate, three meters and every band and gain button.", "A large forward power dial.",
                          "One low bar to park under the spectrum.", "A plain-words status line, and meters with amber and red zones."};
    for (int i = 0; i < 5; ++i) {
        QAction* action = looks->addAction(QString::fromLatin1(names[i]));
        action->setToolTip("<qt>" + QString::fromLatin1(tips[i]) + "</qt>");
        action->setCheckable(true);
        action->setChecked(i == static_cast<int>(SavedAmpLook()));
        group->addAction(action);
        QObject::connect(action, &QAction::triggered, looks, [i, changed] {
            QSettings().setValue("amplifier/look", i);
            AmpLookAge().invalidate();
            if (changed) changed();
        });
    }
    AddMeterColourMenu(menu, {MeterKind::Power, MeterKind::Swr, MeterKind::Temperature});
}

AmpBoard::AmpBoard(std::function<HudAmplifierHooks()> hooks, QWidget* parent) : QWidget(parent), _hooks(std::move(hooks)) {
    setAttribute(Qt::WA_TranslucentBackground);
    setToolTip("<qt>Your amplifier. The buttons switch it, the same as the Classic panel. Right-click for another layout or other meter colours.</qt>");
    auto* timer = new QTimer(this);
    timer->setInterval(100);
    QObject::connect(timer, &QTimer::timeout, this, [this] {
        if (!isVisible()) return;
        FitHeight();
        update();
    });
    timer->start();
}

QSize AmpBoard::DesignSize(AmpLook look) {
    switch (look) {
        case AmpLook::Strip: return {660, 90};
        case AmpLook::Safety: return {660, 196};
        case AmpLook::FrontPanel: return {330, 290};
        default: return {330, 320};
    }
}

std::vector<AmpBoard::Button> AmpBoard::Paint(QPainter& painter, AmpLook look, const HudAmplifierState& state, double peakWatts) {
    Painter out{painter, state, {}};
    painter.setRenderHint(QPainter::Antialiasing);
    switch (look) {
        case AmpLook::Dial: out.Dial(); break;
        case AmpLook::Strip: out.Strip(); break;
        case AmpLook::Safety: out.Safety(peakWatts); break;
        default: out.FrontPanel(); break;
    }
    return out.buttons;
}

void AmpBoard::FitHeight() {
    const auto wanted = [this] {
        const QSize design = DesignSize(SavedAmpLook());
        return std::max(1, width() * design.height() / design.width());
    };
    if (wanted() == height() && minimumHeight() == wanted()) return;
    const auto apply = [this, wanted] {
        setFixedHeight(wanted());
        updateGeometry();
        if (!_inWindow) return;
        QTimer::singleShot(0, this, [this] {
            if (QWidget* top = window()) top->resize(top->width(), top->sizeHint().height());
        });
    };
    // A HUD follows its resize grip as it moves; the window waits until its edge has been let go.
    if (_inWindow) AfterResizeDrag(this, apply);
    else apply();
}

void AmpBoard::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    FitHeight();
}

void AmpBoard::paintEvent(QPaintEvent*) {
    const HudAmplifierHooks hooks = _hooks ? _hooks() : HudAmplifierHooks{};
    const HudAmplifierState state = hooks.state ? hooks.state() : HudAmplifierState{};
    // The peak is held for three seconds.
    if (!_peakAge.isValid() || state.forwardWatts >= _peak || _peakAge.elapsed() > 3000) {
        _peak = state.forwardWatts;
        _peakAge.restart();
    }
    const AmpLook look = SavedAmpLook();
    QPainter p(this);
    const double scale = Scale();
    p.scale(scale, scale);
    _buttons = Paint(p, look, state, _peak);
}

double AmpBoard::Scale() const {
    const QSize design = DesignSize(SavedAmpLook());
    return std::min(width() / static_cast<double>(design.width()), height() / static_cast<double>(design.height()));
}

int AmpBoard::ActionAt(const QPointF& position) const {
    const double scale = Scale();
    if (!(scale > 0.0)) return 0;
    const QPointF at = position / scale;
    for (const Button& b : _buttons)
        if (b.rect.contains(at)) return b.action;
    return 0;
}

void AmpBoard::mousePressEvent(QMouseEvent* event) {
    _pressed = event->button() == Qt::LeftButton ? ActionAt(event->position()) : 0;
    if (_pressed == 0) event->ignore();   // lets a HUD be dragged by the empty parts
}

void AmpBoard::mouseReleaseEvent(QMouseEvent* event) {
    // The amplifier is switched only when the press and the release are on the same button.
    const int pressed = _pressed;
    _pressed = 0;
    if (pressed == 0) {
        event->ignore();
        return;
    }
    if (ActionAt(event->position()) == pressed) Run(pressed);
}

void AmpBoard::Run(int action) {
    if (!_hooks) return;
    const HudAmplifierHooks hooks = _hooks();
    const HudAmplifierState state = hooks.state ? hooks.state() : HudAmplifierState{};
    if (action == Operate) {
        if (hooks.setOperate) hooks.setOperate(!state.operate);
    } else if (action == Follow) {
        if (hooks.setFollow) hooks.setFollow(!state.follow);
    } else if (action == Clear) {
        if (hooks.clearAlarms) hooks.clearAlarms();
    } else if (action == BandMenu || action == GainMenu) {
        const bool band = action == BandMenu;
        QMenu menu;
        for (int i = 0; i < (band ? 9 : 4); ++i) {
            QAction* choice = menu.addAction(band ? QString::fromLatin1(kBands[static_cast<size_t>(i)]) : QString("Gain %1").arg(i + 1));
            choice->setCheckable(true);
            choice->setChecked((band ? state.band : state.gain) == i + 1);
            choice->setData(i + 1);
        }
        const QPointer<AmpBoard> alive(this);   // a HUD can be rebuilt while its menu is open
        const QAction* chosen = menu.exec(QCursor::pos());
        if (!chosen || !alive) return;
        const auto& send = band ? hooks.setBand : hooks.setGain;
        if (send) send(chosen->data().toInt());
    } else if (action > Gain) {
        if (hooks.setGain) hooks.setGain(action - Gain);
    } else if (action > Band) {
        if (hooks.setBand) hooks.setBand(action - Band);
    }
    update();
}

} // namespace hl2::gui
