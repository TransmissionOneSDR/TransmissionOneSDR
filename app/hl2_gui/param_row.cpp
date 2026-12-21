#include "param_row.hpp"

#include "button_icons.hpp"

#include <QAbstractSlider>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPointer>
#include <QSpinBox>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace hl2::gui {

namespace {

QColor KindColour(ParamKind kind) {
    switch (kind) {
    case ParamKind::Threshold: return QColor(232, 96, 72);
    case ParamKind::Strength: return QColor(46, 184, 92);
    case ParamKind::Gain: return QColor(255, 168, 0);
    case ParamKind::Time: return QColor(64, 156, 255);
    case ParamKind::Width: return QColor(168, 120, 240);
    case ParamKind::Count: return QColor(0, 178, 190);
    case ParamKind::Pitch: return QColor(230, 100, 170);
    }
    return QColor(64, 156, 255);
}

// Switched off (not connected yet): a fixed grey, as the theme's style sheet leaves the palette's disabled colour white.
QColor Grey() { return QColor(112, 114, 120); }

// The theme paints every plain widget with the window colour, which shows as a dark box on a section's lighter card.
void SeeThrough(QWidget* w) { w->setStyleSheet(QStringLiteral("background: transparent;")); }

// Where the box's value sits in its range, 0 to 1. Read from the box every time, so a value set with its signals blocked still shows.
double Fraction(const QAbstractSpinBox* box) {
    double low = 0, high = 1, value = 0;
    if (const auto* d = qobject_cast<const QDoubleSpinBox*>(box)) {
        low = d->minimum();
        high = d->maximum();
        value = d->value();
    } else if (const auto* i = qobject_cast<const QSpinBox*>(box)) {
        low = i->minimum();
        high = i->maximum();
        value = i->value();
    }
    return high > low ? std::clamp((value - low) / (high - low), 0.0, 1.0) : 0.0;
}

void SetFraction(QAbstractSpinBox* box, double fraction) {
    fraction = std::clamp(fraction, 0.0, 1.0);
    if (auto* d = qobject_cast<QDoubleSpinBox*>(box)) d->setValue(d->minimum() + fraction * (d->maximum() - d->minimum()));
    else if (auto* i = qobject_cast<QSpinBox*>(box)) i->setValue(static_cast<int>(std::lround(i->minimum() + fraction * (i->maximum() - i->minimum()))));
}

// The row icons, on a 64 x 64 grid with the same pen as the button icons. Strength uses the program's own two-tone waveform.
void DrawKind(QPainter& p, ParamKind kind) {
    switch (kind) {
    case ParamKind::Threshold: {   // a pulse standing above a dashed level
        QPainterPath pulse;
        pulse.moveTo(6, 50);
        pulse.lineTo(22, 50);
        pulse.lineTo(32, 10);
        pulse.lineTo(42, 50);
        pulse.lineTo(58, 50);
        p.drawPath(pulse);
        for (double x = 8; x < 56; x += 14) p.drawLine(QPointF(x, 32), QPointF(x + 6, 32));
        break;
    }
    case ParamKind::Gain: {   // a rising wedge with an arrow head
        p.drawLine(QPointF(10, 52), QPointF(50, 14));
        p.drawLine(QPointF(34, 13), QPointF(51, 13));
        p.drawLine(QPointF(51, 13), QPointF(51, 30));
        p.drawLine(QPointF(10, 56), QPointF(54, 56));
        break;
    }
    case ParamKind::Time:   // a clock face
        p.drawEllipse(QPointF(32, 32), 24, 24);
        p.drawLine(QPointF(32, 32), QPointF(32, 17));
        p.drawLine(QPointF(32, 32), QPointF(44, 38));
        break;
    case ParamKind::Width:   // a two-headed arrow between two posts
        p.drawLine(QPointF(8, 12), QPointF(8, 52));
        p.drawLine(QPointF(56, 12), QPointF(56, 52));
        p.drawLine(QPointF(17, 32), QPointF(47, 32));
        p.drawLine(QPointF(25, 24), QPointF(17, 32));
        p.drawLine(QPointF(25, 40), QPointF(17, 32));
        p.drawLine(QPointF(39, 24), QPointF(47, 32));
        p.drawLine(QPointF(39, 40), QPointF(47, 32));
        break;
    case ParamKind::Count:   // a row of taps
        for (int n = 0; n < 4; ++n) {
            const double x = 11 + 14 * n;
            p.drawLine(QPointF(x, 26), QPointF(x, 52));
            p.drawEllipse(QPointF(x, 16), 3, 3);
        }
        break;
    case ParamKind::Pitch: {   // one cycle and a half of a pure tone
        QPainterPath tone;
        for (int x = 6; x <= 58; ++x) {
            const double y = 32.0 - 18.0 * std::sin((x - 6) * std::numbers::pi / 34.0);
            if (x == 6) tone.moveTo(x, y);
            else tone.lineTo(x, y);
        }
        p.drawPath(tone);
        break;
    }
    case ParamKind::Strength: break;
    }
}

class IconLabel : public QLabel {
public:
    IconLabel(const QString& text, ParamKind kind, QAbstractSpinBox* box, QWidget* parent) : QLabel(text, parent), _box(box), _kind(kind) {
        SeeThrough(this);
        setContentsMargins(kIcon + 7, 0, 0, 0);
        setMinimumHeight(kIcon + 4);
    }

protected:
    void paintEvent(QPaintEvent* event) override {
        QLabel::paintEvent(event);
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QColor colour = _box && _box->isEnabled() ? KindColour(_kind) : Grey();
        const QRect at(0, (height() - kIcon) / 2, kIcon, kIcon);
        if (_kind == ParamKind::Strength) {
            QPalette tint;
            tint.setColor(QPalette::ButtonText, colour);
            ButtonIcon(QStringLiteral("two-tone"), tint, IconPack::Drawn, false).paint(&p, at);
            return;
        }
        p.translate(at.topLeft());
        p.scale(kIcon / 64.0, kIcon / 64.0);
        p.setPen(QPen(colour, 5.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        DrawKind(p, _kind);
    }

private:
    static constexpr int kIcon = 18;
    QPointer<QAbstractSpinBox> _box;
    ParamKind _kind;
};

// A slider underneath so the tooltip catalogue treats it as a control of its row. It keeps no value of its own: the value box is the value.
class ParamDial : public QAbstractSlider {
public:
    ParamDial(QAbstractSpinBox* box, ParamKind kind, QWidget* parent) : QAbstractSlider(parent), _box(box), _kind(kind) {
        setFixedSize(30, 30);
        setFocusPolicy(Qt::NoFocus);   // the value box is the keyboard and screen-reader control
        setCursor(Qt::SizeVerCursor);
        setProperty("noOptionsMenu", true);
        SeeThrough(this);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        if (!_box) return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const bool on = _box->isEnabled();
        const QColor colour = on ? KindColour(_kind) : Grey();
        QColor track = Grey();
        track.setAlpha(80);
        const double fraction = Fraction(_box);
        const QRectF ring = QRectF(rect()).adjusted(2.5, 2.5, -2.5, -2.5);
        p.setPen(QPen(track, 3.0, Qt::SolidLine, Qt::RoundCap));
        p.drawArc(ring, 225 * 16, -270 * 16);
        p.setPen(QPen(colour, 3.0, Qt::SolidLine, Qt::RoundCap));
        if (fraction > 0) p.drawArc(ring, 225 * 16, static_cast<int>(std::lround(-270 * 16 * fraction)));
        const double angle = (225.0 - 270.0 * fraction) * std::numbers::pi / 180.0;
        const QPointF centre = ring.center();
        const QPointF direction(std::cos(angle), -std::sin(angle));
        p.setPen(Qt::NoPen);
        p.setBrush(track);
        p.drawEllipse(centre, 8.0, 8.0);
        p.setPen(QPen(colour, 2.5, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(centre + direction * 2.0, centre + direction * 8.0);
    }
    // Drag up or right to raise, down or left to lower; Shift for a tenth of the speed.
    void mousePressEvent(QMouseEvent* event) override {
        if (!_box || event->button() != Qt::LeftButton) return event->ignore();
        _last = event->globalPosition();
        _fraction = Fraction(_box);
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if (!_box || !(event->buttons() & Qt::LeftButton)) return;
        const QPointF moved = event->globalPosition() - _last;
        _last = event->globalPosition();
        const double travel = event->modifiers() & Qt::ShiftModifier ? 1500.0 : 150.0;
        _fraction = std::clamp(_fraction + (moved.x() - moved.y()) / travel, 0.0, 1.0);
        SetFraction(_box, _fraction);
    }
    void mouseReleaseEvent(QMouseEvent*) override {}
    void wheelEvent(QWheelEvent* event) override { event->ignore(); }   // the wheel scrolls the page, never a setting by accident

private:
    QPointer<QAbstractSpinBox> _box;
    ParamKind _kind;
    QPointF _last;
    double _fraction = 0;
};

class LevelBars : public QWidget {
public:
    LevelBars(QAbstractSpinBox* box, ParamKind kind, QWidget* parent) : QWidget(parent), _box(box), _kind(kind) {
        setFixedSize(22, 18);
        SeeThrough(this);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        if (!_box) return;
        QPainter p(this);
        const int lit = static_cast<int>(std::ceil(Fraction(_box) * 4.0 - 1e-9));
        const QColor colour = _box->isEnabled() ? KindColour(_kind) : Grey();
        QColor off = Grey();
        off.setAlpha(70);
        for (int n = 0; n < 4; ++n) {
            const int h = 6 + 4 * n;
            p.fillRect(QRect(n * 6, height() - h, 4, h), n < lit ? colour : off);
        }
    }

private:
    QPointer<QAbstractSpinBox> _box;
    ParamKind _kind;
};

// Redraws the row's graphics when the value box repaints, changes or is switched on or off.
class RowFollower : public QObject {
public:
    RowFollower(QAbstractSpinBox* box, QWidget* name, QWidget* field, QWidget* dial, QWidget* bars)
        : QObject(dial), _name(name), _field(field), _dial(dial), _bars(bars) {
        box->installEventFilter(this);
        if (auto* d = qobject_cast<QDoubleSpinBox*>(box)) connect(d, &QDoubleSpinBox::valueChanged, this, [this] { Refresh(); });
        if (auto* i = qobject_cast<QSpinBox*>(box)) connect(i, &QSpinBox::valueChanged, this, [this] { Refresh(); });
        _dial->setEnabled(box->isEnabled());
    }
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::EnabledChange) {
            if (_dial) _dial->setEnabled(static_cast<QWidget*>(watched)->isEnabled());
            Refresh();
        } else if (event->type() == QEvent::Paint) {
            Refresh();
        } else if (event->type() == QEvent::HideToParent) {
            SetRowShown(false);
        } else if (event->type() == QEvent::ShowToParent && _rowHidden) {
            SetRowShown(true);
        }
        return false;
    }

    void SetRowShown(bool shown) {
        _rowHidden = !shown;
        for (const QPointer<QWidget>& w : {_name, _field})
            if (w) w->setVisible(shown);
    }

private:
    void Refresh() {
        for (const QPointer<QWidget>& w : {_name, _dial, _bars})
            if (w) w->update();
    }
    QPointer<QWidget> _name, _field, _dial, _bars;
    bool _rowHidden = false;
};

// The form (anywhere in this layout tree) with `w` as one of its rows' widgets.
QFormLayout* FormHolding(QLayout* layout, QWidget* w) {
    if (!layout) return nullptr;
    if (auto* form = qobject_cast<QFormLayout*>(layout)) {
        int row = -1;
        QFormLayout::ItemRole role{};
        form->getWidgetPosition(w, &row, &role);
        if (row >= 0) return form;
    }
    for (int i = 0; i < layout->count(); ++i)
        if (QLayout* child = layout->itemAt(i)->layout())
            if (QFormLayout* found = FormHolding(child, w)) return found;
    return nullptr;
}

// Takes a row whose field is a value box out of the form, keeping the box.
void TakeBoxRow(QFormLayout* form, int row) {
    const QFormLayout::TakeRowResult taken = form->takeRow(row);
    if (taken.labelItem) {
        delete taken.labelItem->widget();
        delete taken.labelItem;
    }
    delete taken.fieldItem;   // the layout item only: the box moves to its new row
}

QString Unit(const QAbstractSpinBox* box) {
    if (const auto* d = qobject_cast<const QDoubleSpinBox*>(box)) return d->suffix().trimmed();
    if (const auto* i = qobject_cast<const QSpinBox*>(box)) return i->suffix().trimmed();
    return {};
}

bool SuitsADial(const QAbstractSpinBox* box) {
    double high = 0;
    if (const auto* d = qobject_cast<const QDoubleSpinBox*>(box)) {
        high = d->maximum();
    } else if (const auto* i = qobject_cast<const QSpinBox*>(box)) {
        if (i->displayIntegerBase() != 10 || i->prefix().startsWith(QLatin1String("0x"))) return false;
        high = i->maximum();
    } else {
        return false;
    }
    const QString unit = Unit(box);
    return high < 50000 && unit != QString(QChar(0x00B0)) && unit != QLatin1String("MHz");
}

ParamKind KindFor(const QString& label, const QString& unit) {
    const QString l = label.toLower();
    if (l.contains("threshold")) return ParamKind::Threshold;
    if (unit == "ms" || unit == "s" || unit == "min" || unit == QString(QChar(0x00B5)) + "s" || unit.startsWith("slot")) return ParamKind::Time;
    if (l.contains("width")) return ParamKind::Width;
    if (unit == "Hz") return ParamKind::Pitch;
    if (unit == "dB" || unit == "W" || unit == "WPM" || l.contains("gain") || l.contains("level") || l.contains("volume") || l.contains("drive"))
        return ParamKind::Gain;
    if (unit == "%" || l.contains("mix") || l.contains("damping") || l.contains("decay") || l.contains("ratio") || l.contains("weight"))
        return ParamKind::Strength;
    return ParamKind::Count;
}

}  // namespace

void AddParamRow(QFormLayout* form, const QString& label, QAbstractSpinBox* spin, ParamKind kind, int atRow) {
    QWidget* owner = form->parentWidget();
    auto* name = new IconLabel(label.endsWith(QLatin1Char(':')) ? label : label + QLatin1Char(':'), kind, spin, owner);
    name->setBuddy(spin);   // a screen reader reads the name with the value box
    auto* field = new QWidget(owner);
    field->setObjectName(QStringLiteral("paramField"));
    field->setStyleSheet(QStringLiteral("QWidget#paramField { background: transparent; }"));   // not the value box inside it
    auto* layout = new QHBoxLayout(field);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);
    auto* dial = new ParamDial(spin, kind, field);
    auto* bars = new LevelBars(spin, kind, field);
    const bool boxHidden = spin->testAttribute(Qt::WA_WState_ExplicitShowHide) && spin->isHidden();
    layout->addWidget(dial);
    spin->setMinimumWidth(130);   // not fixed: a larger text size (Settings > GUI) needs more
    layout->addWidget(spin);
    layout->addWidget(bars);
    layout->addStretch();
    name->setToolTip(spin->toolTip());
    dial->setToolTip(spin->toolTip());
    auto* follower = new RowFollower(spin, name, field, dial, bars);
    form->insertRow(atRow, name, field);
    if (boxHidden) {
        spin->hide();
        follower->SetRowShown(false);
    }
}

void ShowAsParamRows(std::initializer_list<ParamSpec> specs) {
    if (specs.size() == 0 || !specs.begin()->spin) return;
    // The form row holding the first box: the box itself, or the widget (or widgets within widgets) it sits in. Never a whole group box.
    QWidget* oldRow = specs.begin()->spin;
    QFormLayout* form = nullptr;
    while (oldRow->parentWidget() && !qobject_cast<QGroupBox*>(oldRow)) {
        form = FormHolding(oldRow->parentWidget()->layout(), oldRow);
        if (form) break;
        oldRow = oldRow->parentWidget();
    }
    if (!form) return;
    int row = -1;
    QFormLayout::ItemRole role{};
    form->getWidgetPosition(oldRow, &row, &role);
    const int first = row;
    bool wasField = false;   // `oldRow` is itself the one value box
    for (const ParamSpec& spec : specs) {
        if (!spec.spin) continue;
        if (auto* d = qobject_cast<QDoubleSpinBox*>(spec.spin)) {
            d->setPrefix(QString());
            d->setSuffix(QString::fromLatin1(spec.unit));
        } else if (auto* i = qobject_cast<QSpinBox*>(spec.spin)) {
            i->setPrefix(QString());
            i->setSuffix(QString::fromLatin1(spec.unit));
        }
        if (spec.spin == oldRow) {
            wasField = true;
            TakeBoxRow(form, row);
        } else if (QWidget* holder = spec.spin->parentWidget(); holder && holder->layout()) {
            holder->layout()->removeWidget(spec.spin);
        }
        AddParamRow(form, QString::fromLatin1(spec.label), spec.spin, spec.kind, row++);
    }
    if (wasField) return;
    for (QWidget* inner : oldRow->findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
        if (inner->layout() && inner->findChildren<QWidget*>(Qt::FindDirectChildrenOnly).isEmpty()) delete inner;   // an emptied sub-row
    if (oldRow->findChildren<QWidget*>(Qt::FindDirectChildrenOnly).isEmpty()) {
        form->removeRow(oldRow);
        return;
    }
    // What is left (usually the on / off box) goes above its dials.
    int keptRow = -1;
    form->getWidgetPosition(oldRow, &keptRow, &role);
    if (keptRow < 0) return;
    const QFormLayout::TakeRowResult kept = form->takeRow(keptRow);
    if (kept.labelItem) form->insertRow(first, kept.labelItem->widget(), oldRow);
    else form->insertRow(first, oldRow);
    delete kept.labelItem;
    delete kept.fieldItem;
}

void ShowFormSpinsAsParamRows(QWidget* root, const QWidget* leaveOut) {
    for (QAbstractSpinBox* box : root->findChildren<QAbstractSpinBox*>()) {
        if (!box->parentWidget() || !SuitsADial(box) || (leaveOut && leaveOut->isAncestorOf(box))) continue;
        QFormLayout* form = FormHolding(box->parentWidget()->layout(), box);
        if (!form) continue;
        int row = -1;
        QFormLayout::ItemRole role{};
        form->getWidgetPosition(box, &row, &role);
        auto* label = qobject_cast<QLabel*>(form->labelForField(box));
        if (role != QFormLayout::FieldRole || !label || label->text().trimmed().isEmpty()) continue;
        const QString text = label->text();
        const QString tip = label->toolTip();
        if (box->toolTip().isEmpty() && !tip.isEmpty()) box->setToolTip(tip);
        TakeBoxRow(form, row);
        AddParamRow(form, text, box, KindFor(text, Unit(box)), row);
    }
}

void AddParamHeading(QFormLayout* form, const QString& text, QWidget* beforeField) {
    int row = -1;
    QFormLayout::ItemRole role{};
    if (beforeField) form->getWidgetPosition(beforeField, &row, &role);
    auto* heading = new QLabel(text.toUpper(), form->parentWidget());
    QFont font = heading->font();
    font.setBold(true);
    font.setLetterSpacing(QFont::PercentageSpacing, 108);
    heading->setFont(font);
    heading->setObjectName("sectionLabel");   // the theme draws it in the accent colour
    heading->setContentsMargins(0, 10, 0, 2);
    SeeThrough(heading);
    form->insertRow(row, heading);
}

}  // namespace hl2::gui
