#include "interface_panel.hpp"

#include <algorithm>
#include <cmath>

#include <QMenu>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QRegion>
#include <QTimer>
#include <QWheelEvent>

#include "brushed_metal.hpp"
#include "eq_style_widget.hpp"

namespace hl2::gui {
namespace {
const QRectF kScreenArea(282.0, 14.0, 344.0, 192.0);
// The four equalisers side by side, each under its name: the two inputs left of the divider, the two outputs right of it.
const QRectF kEqAreas[] = {{285.0, 36.0, 82.0, 164.0}, {370.0, 36.0, 82.0, 164.0}, {456.0, 36.0, 82.0, 164.0}, {541.0, 36.0, 82.0, 164.0}};
const QPointF kKnobCentres[] = {{108.0, 66.0}, {244.0, 66.0}, {664.0, 96.0}, {728.0, 56.0}};
constexpr double kKnobRadii[] = {20.0, 20.0, 28.0, 18.0};
const QPointF kSockets[] = {{40.0, 92.0}, {176.0, 92.0}};
constexpr double kSweep = 135.0;          // degrees either side of straight up
constexpr double kDragPixels = 150.0;     // for the whole range
constexpr int kKnobCount = 4;
// The Solo panel: mic gain, drive, monitor; 48V and Air under the first, Inst under the second, and the round direct
// monitor button above the headphone socket.
const QPointF kSoloKnobCentres[] = {{118.0, 62.0}, {266.0, 62.0}, {382.0, 90.0}};
constexpr double kSoloKnobRadii[] = {20.0, 20.0, 44.0};
constexpr int kSoloKnobCount = 3;
// The screen panel's edge is quiet until a colour is chosen; the Solo's is red.
MetalLook UsualMetal(PanelStyle style) {
    MetalLook look;
    if (style == PanelStyle::Screen) look.outline = QColor(74, 77, 84);
    return look;
}
const QRectF kSoloSwitches[] = {{92.0, 134.0, 52.0, 24.0}, {92.0, 164.0, 52.0, 24.0}, {240.0, 134.0, 52.0, 24.0}, {462.0, 34.0, 24.0, 24.0}};
}

QString InterfacePanel::MetalPrefix() const { return _style == PanelStyle::Solo ? "gui/metal/soloPanel" : "gui/metal/screenPanel"; }
void InterfacePanel::FillMenu(QMenu& menu) const { FillMetalMenu(menu, MetalPrefix(), UsualMetal(_style)); }
int InterfacePanel::KnobCount() const { return _style == PanelStyle::Solo ? kSoloKnobCount : kKnobCount; }
QPointF InterfacePanel::KnobCentre(int knob) const {
    const int i = std::clamp(knob, 0, KnobCount() - 1);
    return _style == PanelStyle::Solo ? kSoloKnobCentres[i] : kKnobCentres[i];
}
double InterfacePanel::KnobRadius(int knob) const {
    const int i = std::clamp(knob, 0, KnobCount() - 1);
    return _style == PanelStyle::Solo ? kSoloKnobRadii[i] : kKnobRadii[i];
}
QRectF InterfacePanel::SwitchArea(int index) const {
    if (_style == PanelStyle::Solo) return kSoloSwitches[std::clamp(index, 0, 3)];
    return {index < 2 ? 82.0 : 218.0, 134.0 + (index % 2) * 30.0, 52.0, 24.0};
}

InterfacePanel::InterfacePanel(InterfacePanelHooks hooks, QWidget* parent, PanelStyle style)
    : QWidget(parent), _hooks(std::move(hooks)), _style(style) {
    setToolTip(style == PanelStyle::Solo
                   ? "Turn a knob by dragging it up or down, or with the mouse wheel. 48V, Air and Inst are lamps you set by hand to match "
                     "your interface; Direct turns the TX monitor on and off."
                   : "Turn a knob by dragging it up or down, or with the mouse wheel. Drag the columns on the screen to set the equalisers.");
    _receiver = Receiver();
    if (style == PanelStyle::Screen)
        for (int i = 0; i < 4; ++i) _eqs[static_cast<size_t>(i)] = MakeEqualiser(i < 2 ? 5 : _receiver == 2 ? 4 : 3);
    auto* timer = new QTimer(this);   // the knobs and lamps follow changes made elsewhere
    connect(timer, &QTimer::timeout, this, [this] {
        if (!isVisible()) return;
        FollowReceiver();
        // Noted here, not when painting: the equalisers repaint only their own part of the panel, many times a second.
        if (const QString now = Shown(); now != _drawn) {
            _drawn = now;
            update();
        }
    });
    timer->start(100);
}

EqStyleWidget* InterfacePanel::MakeEqualiser(int kind) {
    auto* eq = new EqStyleWidget(this);
    if (_hooks.bindEq) _hooks.bindEq(eq, kind);
    eq->SetStyle(EqStyleWidget::Style::LedColumns);
    eq->SetCompact(true);
    eq->SetHudBacking(0);
    eq->SetAnimate(true);
    return eq;
}

void InterfacePanel::FollowReceiver() {
    if (Receiver() == _receiver) return;
    _receiver = Receiver();
    for (size_t i = 2; i < _eqs.size(); ++i) {
        if (!_eqs[i]) continue;
        delete _eqs[i];
        _eqs[i] = MakeEqualiser(_receiver == 2 ? 4 : 3);
        _eqs[i]->show();
    }
    PlaceEqualisers();
}

QString InterfacePanel::Shown() const {
    QString shown = LoadMetal(MetalPrefix(), UsualMetal(_style)).Key();
    for (int i = 0; i < static_cast<int>(_hooks.knobs.size()); ++i) {
        const PanelKnob& k = _hooks.knobs[static_cast<size_t>(i)];
        shown += QString::number(k.value ? k.value() : 0.0) + (Usable(i) ? '+' : '-');
    }
    for (const PanelSwitch& s : _hooks.switches) shown += (s.on && s.on() ? '1' : '0') + QString((!s.enabled || s.enabled()) ? "+" : "-");
    return shown;
}

double InterfacePanel::Scale() const { return std::max(0.1, std::min(width() / double(DesignWidth()), height() / double(kHeight))); }
QPointF InterfacePanel::Origin() const { return {(width() - DesignWidth() * Scale()) / 2.0, (height() - kHeight * Scale()) / 2.0}; }
QRectF InterfacePanel::Placed(const QRectF& r) const { return {Origin() + r.topLeft() * Scale(), r.size() * Scale()}; }

QRectF InterfacePanel::KnobRect(int knob) const {
    const double r = KnobRadius(knob);
    const QPointF c = KnobCentre(knob);
    return Placed(QRectF(c.x() - r, c.y() - r, 2 * r, 2 * r));
}

QRectF InterfacePanel::SwitchRect(int index) const { return Placed(SwitchArea(index)); }

void InterfacePanel::PlaceEqualisers() {
    for (int i = 0; i < 4; ++i) {
        EqStyleWidget* eq = _eqs[static_cast<size_t>(i)];
        if (!eq) continue;
        eq->SetViewScale(Scale());
        eq->setGeometry(Placed(kEqAreas[i]).toRect());
    }
}

void InterfacePanel::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    PlaceEqualisers();
}

int InterfacePanel::KnobAt(const QPointF& pos) const {
    for (int i = 0; i < KnobCount() && i < static_cast<int>(_hooks.knobs.size()); ++i) {
        if (KnobRect(i).adjusted(-4, -4, 4, 4).contains(pos)) return i;
    }
    return -1;
}

bool InterfacePanel::Usable(int knob) const {
    const PanelKnob& k = _hooks.knobs[static_cast<size_t>(knob)];
    return k.value && k.set && (!k.enabled || k.enabled());
}

void InterfacePanel::Turn(int knob, double value) {
    const PanelKnob& k = _hooks.knobs[static_cast<size_t>(knob)];
    const double lo = k.minimum ? k.minimum() : 0.0, hi = k.maximum ? k.maximum() : 100.0;
    const double stepped = std::round(value / k.step) * k.step;
    k.set(std::clamp(stepped, lo, hi));
    update();
}

void InterfacePanel::mousePressEvent(QMouseEvent* event) {
    const QPointF pos = event->position();
    if (event->button() != Qt::LeftButton) {
        QWidget::mousePressEvent(event);   // the HUD's own menu
        return;
    }
    if (const int knob = KnobAt(pos); knob >= 0) {
        if (Usable(knob)) {
            _dragKnob = knob;
            _dragY = pos.y();
            _dragValue = _hooks.knobs[static_cast<size_t>(knob)].value();
        }
        return;
    }
    for (int i = 0; i < static_cast<int>(_hooks.switches.size()); ++i) {
        const PanelSwitch& s = _hooks.switches[static_cast<size_t>(i)];
        if (!SwitchRect(i).contains(pos)) continue;
        if (s.toggle && (!s.enabled || s.enabled())) s.toggle();
        update();
        return;
    }
    QWidget::mousePressEvent(event);   // the bare panel drags the HUD
}

void InterfacePanel::mouseMoveEvent(QMouseEvent* event) {
    if (_dragKnob < 0) {
        QWidget::mouseMoveEvent(event);
        return;
    }
    const PanelKnob& k = _hooks.knobs[static_cast<size_t>(_dragKnob)];
    const double range = (k.maximum ? k.maximum() : 100.0) - (k.minimum ? k.minimum() : 0.0);
    Turn(_dragKnob, _dragValue + (_dragY - event->position().y()) / kDragPixels * range);
}

void InterfacePanel::mouseReleaseEvent(QMouseEvent* event) {
    if (_dragKnob < 0) QWidget::mouseReleaseEvent(event);
    _dragKnob = -1;
}

void InterfacePanel::wheelEvent(QWheelEvent* event) {
    const int knob = KnobAt(event->position());
    if (knob < 0 || !Usable(knob)) {
        QWidget::wheelEvent(event);
        return;
    }
    const PanelKnob& k = _hooks.knobs[static_cast<size_t>(knob)];
    Turn(knob, k.value() + (event->angleDelta().y() > 0 ? k.step : -k.step));
    event->accept();
}

void InterfacePanel::paintEvent(QPaintEvent* event) {
    QPainter p(this);
    // An equaliser moving, thirty times a second: all that shows behind it is the plain dark screen, so the face, the
    // knobs and the sockets are left alone.
    QRegion screenOnly;
    for (const EqStyleWidget* eq : _eqs)
        if (eq) screenOnly += eq->geometry();
    if (event->region().subtracted(screenOnly).isEmpty()) {
        for (const QRect& dirty : event->region()) p.fillRect(dirty, QColor(5, 6, 8));
        return;
    }
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(Origin());
    p.scale(Scale(), Scale());
    const MetalLook metal = LoadMetal(MetalPrefix(), UsualMetal(_style));
    const QColor screenInk(201, 204, 210);   // on the dark screen
    const QColor ink = metal.on ? InkOn(metal.face) : screenInk;
    const QColor dim = metal.on ? QColor((ink.red() + metal.face.red()) / 2, (ink.green() + metal.face.green()) / 2, (ink.blue() + metal.face.blue()) / 2)
                                : QColor(120, 124, 133);
    const bool solo = _style == PanelStyle::Solo;
    if (metal.on) {
        const double edge = solo ? 5.0 : 3.0;
        const QRectF face(1, 1, DesignWidth() - 2, kHeight - 2);
        PaintBrushed(p, face, metal.face, 13);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(metal.outline, edge));
        p.drawRoundedRect(face.adjusted(edge / 2, edge / 2, -edge / 2, -edge / 2), 12, 12);
        if (!solo) {
            p.setPen(QPen(QColor(58, 61, 68), 1));
            p.setBrush(QColor(5, 6, 8));
            p.drawRoundedRect(kScreenArea, 6, 6);
        }
    } else if (solo) {   // a black face with a red outline
        p.setPen(QPen(QColor(224, 32, 46), 5));
        p.setBrush(QColor(11, 11, 13));
        p.drawRoundedRect(QRectF(3, 3, kSoloWidth - 6, kHeight - 6), 12, 12);
    } else {
        p.setPen(QPen(QColor(74, 77, 84), 1));
        p.setBrush(QColor(28, 30, 34));
        p.drawRoundedRect(QRectF(0.5, 0.5, kWidth - 1, kHeight - 1), 12, 12);
        p.setPen(QPen(QColor(58, 61, 68), 1));
        p.setBrush(QColor(5, 6, 8));
        p.drawRoundedRect(kScreenArea, 6, 6);
    }

    QFont font = p.font();
    font.setPixelSize(11);
    p.setFont(font);
    p.setPen(ink);
    p.drawText(QRectF(14, 11, 120, 16), Qt::AlignLeft | Qt::AlignVCenter, "T1 AUDIO");
    if (solo) p.drawText(QRectF(14, 193, 120, 16), Qt::AlignLeft | Qt::AlignVCenter, "Scarlett Solo");   // bottom left, inside the outline
    if (!solo) {
    p.setPen(screenInk);
    static const char* const rows[] = {"In 1", "In 2", "Out 1", "Out 2"};
    for (int i = 0; i < 4; ++i) p.drawText(QRectF(kEqAreas[i].left(), kEqAreas[i].top() - 17, kEqAreas[i].width(), 15), Qt::AlignCenter, rows[i]);
    p.setPen(QPen(QColor(58, 61, 68), 1));
    p.drawLine(QPointF(454, 22), QPointF(454, 198));

    p.setPen(ink);
    p.drawText(QRectF(636, 44, 56, 16), Qt::AlignCenter, "MOTU");   // over the volume knob (the user's own interface)

    }
    // The inputs, drawn only: two XLR sockets, or on the Solo panel one XLR and an instrument jack.
    const QPointF soloSockets[] = {{44.0, 92.0}, {192.0, 92.0}};
    for (int i = 0; i < 2; ++i) {
        const QPointF c = solo ? soloSockets[i] : kSockets[i];
        if (solo && i == 1) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(195, 197, 203));
            if (metal.on) PaintBrushedDisc(p, c, 19, metal.button);
            else p.drawEllipse(c, 19, 19);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(5, 6, 8));
            p.drawEllipse(c, 10, 10);
            p.setPen(ink);
            p.drawText(QRectF(c.x() - 30, c.y() + 34, 60, 16), Qt::AlignCenter, "2 Inst");
            continue;
        }
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(140, 144, 152));
        if (metal.on) PaintBrushedDisc(p, c, 30, metal.button);
        else p.drawEllipse(c, 30, 30);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(21, 22, 26));
        p.drawEllipse(c, 25, 25);
        p.setPen(QPen(QColor(174, 178, 186), 1));
        p.setBrush(QColor(5, 6, 8));
        for (const QPointF pin : {QPointF(-11, -6), QPointF(11, -6), QPointF(0, 11)}) p.drawEllipse(c + pin, 4, 4);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(195, 197, 203));
        p.drawRect(QRectF(c.x() - 6, c.y() - 30, 12, 7));
        p.setPen(ink);
        p.drawText(QRectF(c.x() - 30, c.y() + 34, 60, 16), Qt::AlignCenter, solo ? QString("1 Mic") : QString("In %1").arg(i + 1));
    }
    // The headphone jack: under the phones dial, or on the Solo panel under the direct monitor button.
    p.save();
    if (solo) p.translate(474.0 - 728.0, 90.0 - 150.0);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(195, 197, 203));
    if (metal.on) PaintBrushedDisc(p, QPointF(728, 150), 16, metal.button);
    else p.drawEllipse(QPointF(728, 150), 16, 16);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(5, 6, 8));
    p.drawEllipse(QPointF(728, 150), 9, 9);
    // A small pair of headphones under it: the band over two ear pieces.
    p.setPen(QPen(ink, 2.5, Qt::SolidLine, Qt::RoundCap));
    p.setBrush(Qt::NoBrush);
    p.drawArc(QRectF(717, 172, 22, 24), 0, 180 * 16);
    p.setPen(Qt::NoPen);
    p.setBrush(ink);
    p.drawRoundedRect(QRectF(714.5, 183, 7, 12), 2.5, 2.5);
    p.drawRoundedRect(QRectF(734.5, 183, 7, 12), 2.5, 2.5);
    p.restore();

    for (int i = 0; i < KnobCount() && i < static_cast<int>(_hooks.knobs.size()); ++i) {
        const PanelKnob& k = _hooks.knobs[static_cast<size_t>(i)];
        const bool usable = Usable(i);
        const QPointF c = KnobCentre(i);
        const double r = KnobRadius(i);
        if (solo) {   // the green ring round each knob
            p.setPen(QPen(QColor(53, 217, 107, usable ? 215 : 70), 3));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(c, r + 5, r + 5);
        }
        const double lo = k.minimum ? k.minimum() : 0.0, hi = k.maximum ? k.maximum() : 100.0;
        const double value = k.value ? k.value() : lo;
        const double fraction = hi > lo ? std::clamp((value - lo) / (hi - lo), 0.0, 1.0) : 0.0;
        p.setPen(QPen(QColor(119, 123, 132), 2));
        p.setBrush(QColor(45, 48, 54));
        if (metal.on) PaintBrushedDisc(p, c, r, metal.button);
        else p.drawEllipse(c, r, r);
        const double angle = (fraction * 2.0 - 1.0) * kSweep * 3.14159265358979 / 180.0;
        const QPointF way(std::sin(angle), -std::cos(angle));
        const QColor mark = metal.on ? InkOn(metal.button) : QColor(255, 255, 255);
        p.setPen(QPen(usable ? mark : QColor(120, 124, 133), 3, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(c + way * r * 0.35, c + way * r * 0.82);
        p.setPen(usable ? ink : dim);
        const double foot = c.y() + r + (solo ? 7 : 3);
        p.drawText(QRectF(c.x() - 40, foot, 80, 14), Qt::AlignCenter, k.label);
        p.drawText(QRectF(c.x() - 40, foot + 14, 80, 14), Qt::AlignCenter, QString::number(value, 'f', k.step < 1.0 ? 1 : 0) + k.suffix);
    }

    for (int i = 0; i < static_cast<int>(_hooks.switches.size()); ++i) {
        const PanelSwitch& s = _hooks.switches[static_cast<size_t>(i)];
        const QRectF area = SwitchArea(i);
        const bool on = s.on && s.on(), usable = !s.enabled || s.enabled();
        const bool round = area.width() == area.height();   // the direct monitor button, its name above it
        p.setPen(QPen(QColor(119, 123, 132), 1));
        p.setBrush(QColor(45, 48, 54));
        if (metal.on) {
            PaintBrushed(p, area, metal.button, round ? area.width() / 2 : 5);
            p.setPen(QPen(QColor(0, 0, 0, 90), 1));
            p.setBrush(Qt::NoBrush);
        }
        if (round) p.drawEllipse(area);
        else p.drawRoundedRect(area, 5, 5);
        // The lamp inside the button: bright with a ring while it is on, a dark dot while off.
        const QPointF lamp = round ? area.center() : QPointF(area.left() + 10.0, area.center().y());
        p.setPen(Qt::NoPen);
        if (on) {
            QColor glow = s.led;
            glow.setAlpha(70);
            p.setBrush(glow);
            p.drawEllipse(lamp, 7.0, 7.0);
        }
        if (metal.on) {   // a dark seat, so the lamp shows on light metal
            p.setBrush(QColor(17, 17, 19));
            p.drawEllipse(lamp, 5.5, 5.5);
        }
        p.setBrush(on ? s.led : s.led.darker(420));
        p.drawEllipse(lamp, 4.0, 4.0);
        const QColor face = metal.on ? InkOn(metal.button) : ink;
        p.setPen(round ? (usable ? ink : dim) : usable ? face : QColor(120, 124, 133));
        if (round) p.drawText(QRectF(area.center().x() - 30, area.top() - 16, 60, 14), Qt::AlignCenter, s.label);
        else p.drawText(area.adjusted(16, 0, 0, 0), Qt::AlignCenter, s.label);
    }
}

} // namespace hl2::gui
