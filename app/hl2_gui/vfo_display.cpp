#include "vfo_display.hpp"

#include <QEvent>
#include <QFontMetrics>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QVariant>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

#include "meter_widget.hpp"
#include "theme.hpp"

namespace hl2::gui {

namespace {
// Display order left-to-right: MHz tens/ones, dot, kHz hundreds/tens/ones,
// dot, Hz hundreds/tens/ones - "14.074.000". Values are digitIndexFromRight
// (0 = 1Hz place ... 7 = 10MHz place); -1 marks a non-interactive separator
// slot. Kept as the one place this ordering is defined - DigitRect and
// DigitIndexAt both walk this same array so hit-testing can never drift
// from what's actually painted.
// Digits 9 and 8 are only shown for VHF/UHF receivers (see SetMaxHz).
constexpr int kLayoutOrder[12] = {9, 8, 7, 6, -1, 5, 4, 3, -1, 2, 1, 0};
constexpr int kDigitPt = 31;        // digit font size (was 24, then 34; user 2026-10-15: larger, then "a tiny bit smaller")
constexpr int kUnitPt = 14;         // the "MHz" suffix
constexpr int kDisplayHeight = 74;  // widget height that fits the digits
} // namespace

VfoDisplayWidget::VfoDisplayWidget(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
    setMinimumHeight(kDisplayHeight); // matches the digit font's own 2026-09-17 size bump (20pt->24pt) - see sizeHint's own remarks
    setMinimumWidth(sizeHint().width()); // never squeezed below the full digit row (the larger font was being clipped in a crowded header row)
}

void VfoDisplayWidget::SetOverlayStyle(bool on) {
    _overlayStyle = on;
    setAttribute(Qt::WA_TranslucentBackground, on);
    setAttribute(Qt::WA_NoSystemBackground, on);
    setAutoFillBackground(false);
    setStyleSheet(on ? QStringLiteral("background: transparent;") : QString());
    UpdateOverlayMask();
    update();
}

QRect VfoDisplayWidget::VisibleTextRect() const {
    QFontMetrics unitFm(QFont("Consolas", kUnitPt));
    QRect r = DigitRect(_digits - 1).united(DigitRect(0));
    r.setRight(r.right() + unitFm.horizontalAdvance(" MHz") + 8);
    // A little margin around the text; also the area other overlays (DX labels) keep clear of.
    return r.adjusted(-8, -3, 4, 5).intersected(rect());
}

void VfoDisplayWidget::UpdateOverlayMask() {
    if (!_overlayStyle) { clearMask(); return; }
    // A mask also clips painting, so it must cover everything drawn (digits, dots, "MHz", the 2 px drop shadow) and no more:
    // anything outside it falls through to the spectrum behind.
    QFontMetrics unitFm(QFont("Consolas", kUnitPt));
    QRect r = DigitRect(_digits - 1).united(DigitRect(0));
    r.setRight(r.right() + unitFm.horizontalAdvance(" MHz") + 8);
    setMask(QRegion(r.adjusted(0, 0, 3, 3).intersected(rect())));
}

void VfoDisplayWidget::SetFrequencyHz(double hz) {
    _frequencyHz = std::clamp(hz, 0.0, _maxHz);
    update();
}

double VfoDisplayWidget::PlaceValue(int digitIndexFromRight) {
    double v = 1.0;
    for (int i = 0; i < digitIndexFromRight; i++) v *= 10.0;
    return v;
}

QSize VfoDisplayWidget::sizeHint() const {
    QFont font("Consolas", kDigitPt, QFont::DemiBold);
    QFontMetrics fm(font);
    const int digitWidth = fm.horizontalAdvance('0');
    const int dotWidth = fm.horizontalAdvance('.');
    // "MHz" unit suffix, 2026-09-17 (user: "add mhz to the frequency
    // readout") - drawn after the last digit in paintEvent, purely a label
    // (not part of kLayoutOrder/DigitRect/DigitIndexAt - no new
    // interactive/scrollable slot), so its width just needs to be
    // accounted for here so the widget reserves room for it.
    QFontMetrics unitFm(QFont("Consolas", kUnitPt));
    const int unitWidth = unitFm.horizontalAdvance(" MHz");
    return QSize(_digits * digitWidth + 2 * dotWidth + unitWidth + 4 + 24, kDisplayHeight);
}

QRect VfoDisplayWidget::DigitRect(int digitIndexFromRight) const {
    QFont font("Consolas", kDigitPt, QFont::DemiBold);
    QFontMetrics fm(font);
    const int digitWidth = fm.horizontalAdvance('0');
    const int dotWidth = fm.horizontalAdvance('.');
    const int textHeight = fm.height();
    const int top = (height() - textHeight) / 2;

    int x = 12;
    for (int slot : kLayoutOrder) {
        if (slot >= _digits) continue;
        const int w = (slot == -1) ? dotWidth : digitWidth;
        if (slot == digitIndexFromRight && slot != -1) return QRect(x, top, w, textHeight);
        x += w;
    }
    return QRect();
}

int VfoDisplayWidget::DigitIndexAt(int x) const {
    QFont font("Consolas", kDigitPt, QFont::DemiBold);
    QFontMetrics fm(font);
    const int digitWidth = fm.horizontalAdvance('0');
    const int dotWidth = fm.horizontalAdvance('.');

    int cx = 12;
    for (int slot : kLayoutOrder) {
        if (slot >= _digits) continue;
        const int w = (slot == -1) ? dotWidth : digitWidth;
        if (x >= cx && x < cx + w) return slot; // -1 for a dot slot = "not over a digit"
        cx += w;
    }
    return -1;
}

void VfoDisplayWidget::RequestStep(int digitIndexFromRight, int direction) {
    if (digitIndexFromRight < 0 || !isEnabled() || _elsewhereHz > 0.0) return;
    const double delta = PlaceValue(digitIndexFromRight) * direction;
    const double target = std::clamp(_frequencyHz + delta, 0.0, _maxHz);
    emit FrequencyChangeRequested(target);
}

void VfoDisplayWidget::wheelEvent(QWheelEvent* event) {
    // Uses _wheelStepHz (the app's global Tuning Step), NOT this digit's
    // own place value - see SetWheelStepHz's own remarks (vfo_display.hpp)
    // for the real bug this fixes. DigitIndexAt is still used to decide
    // WHETHER the cursor is over the frequency digits at all (so scrolling
    // over blank widget margin still falls through to whatever's behind
    // it), just not which digit for the step AMOUNT anymore - clicking a
    // digit's own upper/lower half (RequestStep, via mousePressEvent) is
    // deliberately untouched and still uses PlaceValue.
    const int digit = DigitIndexAt(event->position().toPoint().x());
    if (digit < 0 || !isEnabled() || _elsewhereHz > 0.0) {
        event->ignore();
        return;
    }
    const int direction = event->angleDelta().y() > 0 ? 1 : -1;
    const double target = std::clamp(_frequencyHz + _wheelStepHz * direction, 0.0, _maxHz);
    emit FrequencyChangeRequested(target);
    event->accept();
}

void VfoDisplayWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton) return;
    const int digit = DigitIndexAt(event->pos().x());
    if (digit < 0) return;
    // Upper half of the widget steps up, lower half steps down - matches
    // the click convention on real radios' own VFO digit displays.
    const int direction = (event->pos().y() < height() / 2) ? 1 : -1;
    RequestStep(digit, direction);
}

void VfoDisplayWidget::mouseMoveEvent(QMouseEvent* event) {
    const int digit = DigitIndexAt(event->pos().x());
    if (digit != _hoverDigit) {
        _hoverDigit = digit;
        update();
    }
}

void VfoDisplayWidget::leaveEvent(QEvent* /*event*/) {
    if (_hoverDigit != -1) {
        _hoverDigit = -1;
        update();
    }
}

void VfoDisplayWidget::paintEvent(QPaintEvent* /*event*/) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);

    // Card background, same visual language as QLineEdit/MeterWidget (not in the overlay look: text only).
    if (!_overlayStyle) {
    p.setPen(QPen(QColor("#26282d"), 1));
    p.setBrush(PanelGradientBrush(rect(), QColor("#101114")));
    p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 8, 8);
    }

    const bool elsewhere = _elsewhereHz > 0.0;
    const double shownHz = elsewhere ? _elsewhereHz : _frequencyHz;
    const QString digits = QString::number(static_cast<qint64>(std::llround(shownHz))).rightJustified(_digits, '0');

    QFont font("Consolas", kDigitPt, QFont::DemiBold);
    p.setFont(font);
    QFontMetrics fm(font);
    const int digitWidth = fm.horizontalAdvance('0');
    const int dotWidth = fm.horizontalAdvance('.');
    const int textHeight = fm.height();
    const int top = (height() - textHeight) / 2;

    int x = 12;
    for (int slot : kLayoutOrder) {
        if (slot >= _digits) continue;
        if (slot == -1) {
            p.setPen(QColor("#7a7a7e"));
            if (_overlayStyle) { p.setPen(QColor(0, 0, 0, 200)); p.drawText(QRect(x + 2, top + 2, dotWidth, textHeight), Qt::AlignCenter, "."); p.setPen(QColor("#7a7a7e")); }
            p.drawText(QRect(x, top, dotWidth, textHeight), Qt::AlignCenter, ".");
            x += dotWidth;
            continue;
        }
        const bool hovered = isEnabled() && !elsewhere && slot == _hoverDigit;
        // 2026-09-21 (user): the digits themselves use this receiver's accent color too (the "MHz" suffix already
        // did); the hovered digit steps to the lighter accent so the hover cue is still visible.
        p.setPen(hovered ? AccentLightColor(_accentPresetOverride) : (isEnabled() || elsewhere ? AccentColor(_accentPresetOverride) : QColor("#5a5a5e")));
        QChar ch = digits.at(_digits - 1 - slot);
        if (slot >= kDigitCount && shownHz < PlaceValue(slot)) ch = QChar(' ');
        if (_overlayStyle) { // soft shadow so the digits stay readable over the trace
            const QPen keep = p.pen();
            p.setPen(QColor(0, 0, 0, 200));
            p.drawText(QRect(x + 2, top + 2, digitWidth, textHeight), Qt::AlignCenter, QString(ch));
            p.setPen(keep);
        }
        p.drawText(QRect(x, top, digitWidth, textHeight), Qt::AlignCenter, QString(ch));
        x += digitWidth;
    }

    // "MHz" unit suffix, 2026-09-17 (user: "add mhz to the frequency
    // readout") - a smaller label after the last (1Hz-place) digit, not
    // part of kLayoutOrder, so it's purely cosmetic and doesn't
    // participate in digit hit-testing/scrolling.
    // Recolored to this RX's own accent, 2026-09-18 (user: "the frequency
    // display for each rx can you have the colour match each rx's accent
    // colours") - the digits themselves stay untouched (still plain white/
    // gray, accent-light only on hover - a deliberate legibility choice,
    // see that pen's own remarks above) since making all eight digits
    // accent-colored would also drown out that hover cue. Same "identity
    // label in accent, live value stays neutral" split MeterWidget's own
    // paintEvent already uses (its _label text is
    // AccentColor(_accentPresetOverride), its live value stays plain
    // white) - this suffix is this widget's own equivalent of that label,
    // so it gets the same treatment for a real, always-visible per-RX
    // color identity instead of the hover-only accent flash this widget
    // had before.
    QFont unitFont("Consolas", kUnitPt);
    p.setFont(unitFont);
    p.setPen(AccentColor(_accentPresetOverride));
    QFontMetrics unitFm(unitFont);
    const int unitWidth = unitFm.horizontalAdvance(" MHz");
    if (_overlayStyle) { p.setPen(QColor(0, 0, 0, 200)); p.drawText(QRect(x + 6, top + 2, unitWidth, textHeight), Qt::AlignVCenter | Qt::AlignLeft, " MHz"); p.setPen(AccentColor(_accentPresetOverride)); }
    p.drawText(QRect(x + 4, top, unitWidth, textHeight), Qt::AlignVCenter | Qt::AlignLeft, " MHz");
}

} // namespace hl2::gui

namespace hl2::gui {

namespace {
// Keeps the readout centred at the top of the spectrum.
class VfoOverlayPositioner : public QObject {
public:
    VfoOverlayPositioner(VfoDisplayWidget* vfo, QWidget* host, QWidget* meter, QWidget* area)
        : QObject(host), _vfo(vfo), _host(host), _meter(meter), _area(area ? area : host) {
        host->installEventFilter(this);
        if (_area != host) _area->installEventFilter(this);
    }
    ~VfoOverlayPositioner() override {
        // Spectrum widgets must not keep laying DX labels out around overlays that are gone. At shutdown the area (created
        // before this object, so destroyed first) may already be gone: _area is a QPointer.
        if (!_area) return;
        for (QObject* child : _area->children()) {
            if (child->isWidgetType() && child->property("dxKeepClear").isValid()) {
                child->setProperty("dxKeepClear", QVariant());
                static_cast<QWidget*>(child)->update();
            }
        }
    }
    void Reposition() {
        if (!_area) return;
        _vfo->resize(_vfo->sizeHint());
        _vfo->UpdateOverlayMask();
        // Positions are relative to the spectrum area but parented to the host, so the overlays stay put when the
        // splitter is dragged and the spectrum shrinks.
        const QPoint origin = _area == _host ? QPoint(0, 0) : _area->mapTo(_host, QPoint(0, 0));
        // The frequency readout is centred on its own; the signal meter goes to the far right (user, 2026-10-15).
        _vfo->move(origin.x() + std::max(0, (_area->width() - _vfo->width()) / 2), origin.y() + 4);
        if (_meter) {
            _meter->resize(_meter->sizeHint());
            _meter->move(origin.x() + std::max(0, _area->width() - _meter->width() - 12), origin.y() + 17);
            _meter->raise();
        }
        _vfo->raise();
        const QRect vfoRect = _vfo->VisibleTextRect().translated(_vfo->pos());
        // Tell the spectrum widget(s) in the host where the overlays are so DX spot labels are laid out below them.
        // (in the spectrum widgets' own coordinates)
        QVariantList keepClear;
        keepClear << vfoRect.translated(-origin);
        if (_meter) keepClear << _meter->geometry().translated(-origin);
        for (QObject* child : _area->children()) {
            if (child == _vfo || child == _meter || !child->isWidgetType()) continue;
            if (child->property("dxKeepClear").toList() == keepClear) continue;
            child->setProperty("dxKeepClear", keepClear);
            static_cast<QWidget*>(child)->update();
        }
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if ((watched == _host || watched == _area) &&
            (event->type() == QEvent::Resize || event->type() == QEvent::Move || event->type() == QEvent::Show || event->type() == QEvent::ChildAdded)) {
            Reposition();
        }
        return QObject::eventFilter(watched, event);
    }

private:
    VfoDisplayWidget* _vfo;
    QWidget* _host;
    QWidget* _meter;
    QPointer<QWidget> _area;
};
} // namespace

void PlaceVfoOnSpectrum(VfoDisplayWidget* vfo, QWidget* host, QWidget* meter, QWidget* area) {
    if (!vfo || !host) return;
    ReleaseVfoFromSpectrum(vfo, meter);
    vfo->setParent(host);
    vfo->SetOverlayStyle(true);
    if (meter) {
        meter->setParent(host);
        meter->setAttribute(Qt::WA_TranslucentBackground);
        meter->setAttribute(Qt::WA_NoSystemBackground);
        meter->setAttribute(Qt::WA_TransparentForMouseEvents); // display only; clicks go to the spectrum behind it
        if (auto* meterWidget = dynamic_cast<MeterWidget*>(meter)) meterWidget->SetLabelsBeside(true); // name left, reading right of the bar
        meter->setStyleSheet("background: transparent;");
        meter->show();
    }
    auto* positioner = new VfoOverlayPositioner(vfo, host, meter, area);
    vfo->setProperty("overlayPositioner", QVariant::fromValue(static_cast<QObject*>(positioner)));
    positioner->Reposition();
    vfo->show();
}

void ReleaseVfoFromSpectrum(VfoDisplayWidget* vfo, QWidget* meter) {
    if (!vfo) return;
    if (auto* positioner = qvariant_cast<QObject*>(vfo->property("overlayPositioner"))) {
        delete positioner; // its destructor clears the DX-label keep-clear rects
        vfo->setProperty("overlayPositioner", QVariant());
    }
    vfo->SetOverlayStyle(false);
    if (meter) {
        meter->setAttribute(Qt::WA_TranslucentBackground, false);
        meter->setAttribute(Qt::WA_NoSystemBackground, false);
        meter->setAttribute(Qt::WA_TransparentForMouseEvents, false);
        if (auto* meterWidget = dynamic_cast<MeterWidget*>(meter)) meterWidget->SetLabelsBeside(false);
        meter->setStyleSheet(QString());
    }
}

void VfoDisplayWidget::SetMaxHz(double hz) {
    _maxHz = std::max(hz, 1.0);
    _frequencyHz = std::min(_frequencyHz, _maxHz);
    UpdateDigits();
}

void VfoDisplayWidget::ShowElsewhereHz(double hz) {
    if (hz == _elsewhereHz) return;
    if (_elsewhereHz <= 0.0) setProperty("ownToolTip", toolTip());
    _elsewhereHz = std::max(hz, 0.0);
    setToolTip(_elsewhereHz > 0.0 ? QStringLiteral("The DAB channel now playing. Your own frequency comes back when DAB is stopped.")
                                  : property("ownToolTip").toString());
    _hoverDigit = -1;
    UpdateDigits();
}

void VfoDisplayWidget::UpdateDigits() {
    _digits = std::max(kDigitCount, static_cast<int>(QString::number(static_cast<qint64>(std::max(_maxHz, _elsewhereHz))).size()));
    setMinimumWidth(sizeHint().width());
    updateGeometry();
    if (auto* positioner = qvariant_cast<QObject*>(property("overlayPositioner"))) static_cast<VfoOverlayPositioner*>(positioner)->Reposition();
    update();
}

} // namespace hl2::gui
