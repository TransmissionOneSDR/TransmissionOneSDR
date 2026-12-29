#include "rx_board.hpp"
#include "after_resize_drag.hpp"
#include "meter_gradients.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QSettings>
#include <QTimer>

namespace hl2::gui {

namespace {
const QColor kText(235, 244, 255), kDim(160, 178, 194), kGreen(40, 190, 135), kBlue(55, 138, 221), kRed(235, 90, 70), kAmber(255, 190, 70);

std::function<RxBoardData()>& Source() {
    static std::function<RxBoardData()> source;
    return source;
}
std::function<void()>& Handler() {
    static std::function<void()> handler;
    return handler;
}

double Fraction(double v, double lo, double hi) { return std::clamp((v - lo) / (hi - lo), 0.0, 1.0); }
double Signal(double dbm) { return Fraction(dbm, -127.0, -33.0); }   // S1 .. S9 + 40

void Text(QPainter& p, const QRectF& r, int flags, const QString& text, const QColor& color, int px) {
    QFont f = p.font();
    f.setPixelSize(px);
    f.setBold(true);
    p.setFont(f);
    p.setPen(QColor(0, 0, 0, 190));   // a dark edge, readable on a see-through HUD
    p.drawText(r.translated(1, 1), flags, text);
    p.setPen(color);
    p.drawText(r, flags, text);
}

// A bar's kind and range, for its colours. A plain colour is used for the bars that are not a reading with limits.
struct Tint {
    MeterKind kind = MeterKind::None;
    double lo = 0, hi = 1;
    QColor plain{};
};
const Tint kSignal{MeterKind::Signal, -127, -33}, kAudio{MeterKind::Audio, -60, 0}, kAdc{MeterKind::Adc, -120, 0}, kAgcGain{MeterKind::Agc, -50, 125},
    kAgcLevel{MeterKind::Agc, -125, 125};

void Bar(QPainter& p, const QRectF& track, double fraction, const Tint& tint) {
    p.fillRect(track, QColor(255, 255, 255, 35));
    if (tint.plain.isValid()) p.fillRect(QRectF(track.left(), track.top(), track.width() * fraction, track.height()), tint.plain);
    else FillMeterBar(p, track, fraction, tint.kind, tint.lo, tint.hi);
}

void Row(QPainter& p, double y, const QString& name, double fraction, const Tint& color, const QString& value) {
    Text(p, QRectF(8, y, 80, 18), Qt::AlignLeft | Qt::AlignVCenter, name, kDim, 12);
    Bar(p, QRectF(90, y + 5, 138, 8), fraction, color);
    Text(p, QRectF(230, y, 64, 18), Qt::AlignRight | Qt::AlignVCenter, value, kText, 12);
}

// The quiet level: a tenth of the last 30 seconds was weaker than this. Measured through the same filter as the signal.
double Quiet(const std::deque<double>& history, double now) {
    if (history.empty()) return now;
    std::vector<double> sorted(history.begin(), history.end());
    const auto nth = sorted.begin() + static_cast<std::ptrdiff_t>(sorted.size() / 10);
    std::nth_element(sorted.begin(), nth, sorted.end());
    return *nth;
}

QString Db(double v) { return QString::number(std::lround(v)); }
QColor AdcColor(double peak) { return peak > -6.0 ? kRed : peak > -12.0 ? kAmber : kGreen; }
QString SignalName(const RxBoardData& d) { return d.receiver == 2 ? "RX2 signal" : "Signal"; }
QString AgcName(const RxBoardData& d) { return d.receiver == 2 ? "AGC gain (RX1)" : "AGC gain"; }

void Grouped(QPainter& p, const RxBoardData& d, const std::deque<double>& history) {
    double y = 4;
    const auto head = [&](const char* title) {
        Text(p, QRectF(8, y, 280, 20), Qt::AlignLeft | Qt::AlignVCenter, title, kText, 13);
        p.fillRect(QRectF(8, y + 21, 284, 1), QColor(255, 255, 255, 40));
        y += 25;
    };
    const auto row = [&](const QString& name, double fraction, const Tint& color, const QString& value) {
        Row(p, y, name, fraction, color, value);
        y += 22;
    };
    const double quiet = Quiet(history, d.signalDbm);
    head(d.receiver == 2 ? "RX2 signal" : "Signal");
    row("S-meter", Signal(d.signalDbm), kSignal, SUnitText(d.signalDbm));
    row("Quiet level", Signal(quiet), Tint{.plain = kDim}, SUnitText(quiet));
    row("Audio", Fraction(d.audioDb, -60, 0), kAudio, Db(d.audioDb) + " dB");
    head("Radio input");
    row("ADC peak", Fraction(d.adcPeak, -120, 0), kAdc, Db(d.adcPeak));
    row("ADC average", Fraction(d.adcAvg, -120, 0), kAdc, Db(d.adcAvg));
    head(d.receiver == 2 ? "AGC (RX1)" : "AGC");
    row("Gain", Fraction(d.agcGain, -50, 125), kAgcGain, Db(d.agcGain) + " dB");
    row("Average", Fraction(d.agcAvg, -125, 125), kAgcLevel, Db(d.agcAvg));
    row("Peak", Fraction(d.agcPeak, -125, 125), kAgcLevel, Db(d.agcPeak));
}

void SMeter(QPainter& p, const RxBoardData& d) {
    const QPointF c(150, 158);
    const QRectF arc(c.x() - 120, c.y() - 120, 240, 240);
    const double s9 = Signal(-73.0);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(255, 255, 255, 40), 14, Qt::SolidLine, Qt::FlatCap));
    p.drawArc(arc, 0, 180 * 16);
    p.setPen(QPen(QColor(235, 90, 70, 120), 14, Qt::SolidLine, Qt::FlatCap));
    p.drawArc(arc, 0, static_cast<int>(180 * 16 * (1.0 - s9)));
    const double fraction = Signal(d.signalDbm);
    DrawMeterArc(p, arc, 14, fraction, MeterKind::Signal, -127, -33);
    const auto point = [&](double f, double radius) {
        const double a = 3.14159265358979 * (1.0 - f);
        return QPointF(c.x() + radius * std::cos(a), c.y() - radius * std::sin(a));
    };
    const std::pair<const char*, double> marks[] = {{"1", -121}, {"3", -109}, {"5", -97}, {"7", -85}, {"9", -73}, {"+20", -53}, {"+40", -33}};
    for (const auto& [name, dbm] : marks) {
        const QPointF at = point(Signal(dbm), 96);
        Text(p, QRectF(at.x() - 18, at.y() - 8, 36, 16), Qt::AlignCenter, name, dbm > -73 ? kRed : kDim, 12);
    }
    p.setPen(QPen(kText, 3, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(c, point(fraction, 112));
    p.setBrush(kText);
    p.drawEllipse(c, 5, 5);
    Text(p, QRectF(0, 166, 300, 36), Qt::AlignCenter, SUnitText(d.signalDbm), kText, 30);
    Text(p, QRectF(0, 202, 300, 16), Qt::AlignCenter, SignalName(d) + "   " + Db(d.signalDbm) + " dBm", kDim, 12);
    Row(p, 228, "ADC peak", Fraction(d.adcPeak, -120, 0), kAdc, Db(d.adcPeak));
    Row(p, 250, AgcName(d), Fraction(d.agcGain, -50, 125), kAgcGain, Db(d.agcGain) + " dB");
    Row(p, 272, "Audio", Fraction(d.audioDb, -60, 0), kAudio, Db(d.audioDb) + " dB");
}

void History(QPainter& p, const RxBoardData& d, const std::deque<double>& history) {
    double peak = d.signalDbm;
    for (double v : history) peak = std::max(peak, v);
    const double quiet = Quiet(history, d.signalDbm);
    Text(p, QRectF(8, 4, 150, 36), Qt::AlignLeft | Qt::AlignVCenter, SUnitText(d.signalDbm), kText, 30);
    Text(p, QRectF(150, 6, 142, 16), Qt::AlignRight, "peak " + SUnitText(peak), kText, 12);
    Text(p, QRectF(150, 22, 142, 16), Qt::AlignRight, SignalName(d) + ", last 30 s", kDim, 11);
    const QRectF plot(8, 48, 284, 190);
    p.fillRect(plot, QColor(255, 255, 255, 18));
    const auto y = [&](double dbm) { return plot.bottom() - Signal(dbm) * plot.height(); };
    p.setPen(QPen(QColor(235, 90, 70, 110), 1, Qt::DashLine));
    p.drawLine(QPointF(plot.left(), y(-73)), QPointF(plot.right(), y(-73)));
    Text(p, QRectF(plot.left() + 3, y(-73) - 14, 30, 14), Qt::AlignLeft, "S9", kDim, 11);
    if (history.size() > 1) {
        const double step = plot.width() / (RxBoard::kSamples - 1);
        const double start = plot.right() - step * (history.size() - 1);
        QPainterPath line;
        for (size_t i = 0; i < history.size(); ++i) {
            const QPointF at(start + step * i, y(history[i]));
            if (i == 0) line.moveTo(at);
            else line.lineTo(at);
        }
        QPainterPath fill = line;
        fill.lineTo(plot.right(), plot.bottom());
        fill.lineTo(start, plot.bottom());
        fill.closeSubpath();
        const QLinearGradient colours = MeterGradient(MeterKind::Signal, -127, -33, plot.bottomLeft(), plot.topLeft());
        if (TronLook(MeterKind::Signal)) DrawTronGrid(p, plot);
        p.setOpacity(0.35);
        p.fillPath(fill, colours);
        p.setOpacity(1.0);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QBrush(colours), 1.5));
        p.drawPath(line);
    }
    p.setPen(QPen(kAmber, 1, Qt::DashLine));
    p.drawLine(QPointF(plot.left(), y(quiet)), QPointF(plot.right(), y(quiet)));
    Text(p, QRectF(plot.right() - 60, y(quiet) - 14, 56, 14), Qt::AlignRight, "quiet", kAmber, 11);
    Row(p, 248, "ADC peak", Fraction(d.adcPeak, -120, 0), kAdc, Db(d.adcPeak));
    Row(p, 270, AgcName(d), Fraction(d.agcGain, -50, 125), kAgcGain, Db(d.agcGain) + " dB");
}

void Health(QPainter& p, const RxBoardData& d, const std::deque<double>& history) {
    const double headroom = std::max(0.0, -d.adcPeak);
    const double above = std::max(0.0, d.signalDbm - Quiet(history, d.signalDbm));
    Text(p, QRectF(8, 6, 284, 16), Qt::AlignLeft, "Radio input headroom", kDim, 12);
    Text(p, QRectF(8, 24, 150, 36), Qt::AlignLeft | Qt::AlignVCenter, Db(headroom) + " dB", kText, 30);
    Text(p, QRectF(150, 34, 142, 18), Qt::AlignRight, headroom < 6 ? "overload risk" : headroom < 12 ? "getting close" : "safe", AdcColor(d.adcPeak), 14);
    // The input level against the top of the converter, over its last 60 dB.
    const QRectF track(8, 66, 284, 16);
    const auto x = [&](double dbfs) { return track.left() + Fraction(dbfs, -60, 0) * track.width(); };
    p.fillRect(QRectF(QPointF(track.left(), track.top()), QPointF(x(-12), track.bottom())), QColor(40, 190, 135, 120));
    p.fillRect(QRectF(QPointF(x(-12), track.top()), QPointF(x(-6), track.bottom())), QColor(255, 190, 70, 150));
    p.fillRect(QRectF(QPointF(x(-6), track.top()), QPointF(track.right(), track.bottom())), QColor(235, 90, 70, 160));
    p.fillRect(QRectF(x(d.adcPeak) - 2, track.top() - 4, 4, track.height() + 8), kText);
    Text(p, QRectF(8, 100, 284, 16), Qt::AlignLeft, SignalName(d) + " above the quiet level", kDim, 12);
    Text(p, QRectF(8, 118, 284, 36), Qt::AlignLeft | Qt::AlignVCenter, Db(above) + " dB", kText, 30);
    Bar(p, QRectF(8, 160, 284, 10), Fraction(above, 0, 50), Tint{.plain = kBlue});
    Row(p, 190, "S-meter", Signal(d.signalDbm), kSignal, SUnitText(d.signalDbm));
    Row(p, 212, AgcName(d), Fraction(d.agcGain, -50, 125), kAgcGain, Db(d.agcGain) + " dB");
    Row(p, 234, "Audio", Fraction(d.audioDb, -60, 0), kAudio, Db(d.audioDb) + " dB");
    Text(p, QRectF(8, 268, 284, 18), Qt::AlignLeft, headroom < 6 ? "Add some attenuation." : "The input level is fine.", headroom < 6 ? kRed : kDim, 12);
}
} // namespace

QString SUnitText(double dbm) {
    if (dbm > -73.0 + 0.5) return QString("S9 +%1").arg(std::lround(dbm + 73.0));
    return QString("S%1").arg(std::clamp(static_cast<int>(std::lround((dbm + 127.0) / 6.0)), 0, 9));
}

RxMeterLook SavedRxMeterLook() { return static_cast<RxMeterLook>(std::clamp(QSettings().value("rxMeters/look", 1).toInt(), 0, 4)); }
int SavedRxMeterReceiver() { return QSettings().value("rxMeters/receiver", 1).toInt() == 2 ? 2 : 1; }

void AddRxMeterLookMenu(QMenu& menu, std::function<void()> changed) {
    const auto choices = [&menu](const char* title, const QStringList& names, const QStringList& tips, int current, std::function<void(int)> chosen) {
        auto* sub = menu.addMenu(QString::fromLatin1(title));
        sub->setToolTipsVisible(true);
        auto* group = new QActionGroup(sub);
        for (int i = 0; i < names.size(); ++i) {
            QAction* action = sub->addAction(names[i]);
            action->setToolTip("<qt>" + tips[i] + "</qt>");
            action->setCheckable(true);
            action->setChecked(i == current);
            group->addAction(action);
            QObject::connect(action, &QAction::triggered, sub, [chosen, i] { chosen(i); });
        }
    };
    choices("Meter layout", {"Classic (separate meters)", "Grouped bars", "Big S-meter", "Signal history", "Headroom and health"},
            {"The separate meters, with your meter style.", "Signal, radio input and AGC, grouped.", "A large S-meter dial with a few small bars.",
             "The signal over the last 30 seconds, with its peak and quiet level.", "How close the radio is to overload, and how far the signal is above the quiet level."},
            static_cast<int>(SavedRxMeterLook()), [changed](int i) {
                if (i == static_cast<int>(SavedRxMeterLook())) return;
                QSettings().setValue("rxMeters/look", i);
                for (QWidget* widget : QApplication::allWidgets()) {   // every HUD that shows the board, not only the RX meters' own
                    if (auto* board = dynamic_cast<RxBoard*>(widget)) board->LookChanged();
                }
                if (changed) changed();
                if (Handler()) Handler()();
            });
    choices("Signal from", {"RX1", "RX2"},
            {"The signal strength of receiver 1.", "The signal strength of receiver 2. The ADC figures are the whole radio's; AGC stays RX1's."},
            SavedRxMeterReceiver() - 1, [](int i) { QSettings().setValue("rxMeters/receiver", i + 1); });
    AddMeterColourMenu(menu, {MeterKind::Signal, MeterKind::Audio, MeterKind::Adc, MeterKind::Agc});
}

void SetRxMeterLookHandler(std::function<void()> handler) { Handler() = std::move(handler); }
void SetRxBoardSource(std::function<RxBoardData()> source) { Source() = std::move(source); }

void PaintRxBoard(QPainter& p, const QSize& size, RxMeterLook look, const RxBoardData& data, const std::deque<double>& history) {
    const double scale = std::min(size.width() / double(RxBoard::kDesignWidth), size.height() / double(RxBoard::DesignHeight(look)));
    if (!(scale > 0.0)) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.translate((size.width() - RxBoard::kDesignWidth * scale) / 2.0, 0.0);
    p.scale(scale, scale);
    switch (look) {
        case RxMeterLook::SMeter: SMeter(p, data); break;
        case RxMeterLook::History: History(p, data, history); break;
        case RxMeterLook::Health: Health(p, data, history); break;
        default: Grouped(p, data, history); break;
    }
    p.restore();
}

RxBoard::RxBoard(QWidget* parent) : QWidget(parent) {
    setAttribute(Qt::WA_TranslucentBackground);
    setToolTip("<qt>Your receive meters: signal strength, the radio's input level and AGC. Right-click for another layout, other meter colours or the other receiver. While this is open, the signal meter beside that receiver's frequency is put away.</qt>");
    auto* timer = new QTimer(this);
    timer->setInterval(kSampleMs);
    QObject::connect(timer, &QTimer::timeout, this, [this] {
        if (!Source()) return;
        const RxBoardData d = Source()();
        if (d.receiver != _receiver) {   // the other receiver's past is not this one's
            _history.clear();
            _receiver = d.receiver;
        }
        if (d.signalDbm > -132.5) _history.push_back(d.signalDbm);   // not while disconnected
        while (_history.size() > static_cast<size_t>(kSamples)) _history.pop_front();
        if (isVisible()) update();
    });
    timer->start();
}

void RxBoard::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    const int wanted = width() * DesignHeight(SavedRxMeterLook()) / kDesignWidth;
    if (!_followWidth || wanted == height()) return;
    AfterResizeDrag(this, [this] {   // until then the picture is drawn evenly inside what room there is
        FitHeight();
        QTimer::singleShot(0, this, [this] {
            if (QWidget* top = window()) top->resize(top->width(), top->sizeHint().height());
        });
    });
}

void RxBoard::FitHeight() {
    setFixedHeight(width() * DesignHeight(SavedRxMeterLook()) / kDesignWidth);
    updateGeometry();
}

void RxBoard::SetHudHeight(int full) {
    _hudHeight = full;
    setFixedHeight(full * DesignHeight(SavedRxMeterLook()) / kDesignHeight);
    updateGeometry();
}

void RxBoard::LookChanged() {
    if (_hudHeight <= 0) return;   // in a window: the window fits the board itself
    SetHudHeight(_hudHeight);
    if (_refit) _refit();
}

void RxBoard::paintEvent(QPaintEvent*) {
    QPainter p(this);
    PaintRxBoard(p, size(), SavedRxMeterLook(), Source() ? Source()() : RxBoardData{}, _history);
}

} // namespace hl2::gui
