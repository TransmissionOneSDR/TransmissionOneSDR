#include "tx_board.hpp"
#include "after_resize_drag.hpp"
#include "meter_gradients.hpp"

#include <algorithm>
#include <cmath>

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QMenu>
#include <QPainter>
#include <QSettings>
#include <QTimer>

namespace hl2::gui {

namespace {
const QColor kText(235, 244, 255), kDim(160, 178, 194), kGreen(40, 190, 135), kBlue(55, 138, 221), kRed(235, 90, 70), kAmber(255, 190, 70);

std::function<TxBoardData()>& Source() {
    static std::function<TxBoardData()> source;
    return source;
}

std::function<void()>& Handler() {
    static std::function<void()> handler;
    return handler;
}

double Level(double db) { return std::clamp((db + 30.0) / 42.0, 0.0, 1.0); }   // the level meters' -30..+12 dB
double Gain(double db) { return std::clamp(db / 25.0, 0.0, 1.0); }             // the gain reduction meters' 0..25 dB
double Power(double watts) { return std::clamp(watts / (watts > 12.0 ? 200.0 : 10.0), 0.0, 1.0); }   // radio, or amplifier
double Swr(double swr) { return std::clamp((swr - 1.0) / 2.0, 0.0, 1.0); }
// A bar's kind and range, for its colours.
struct Tint { MeterKind kind; double lo, hi; };
constexpr Tint kMic{MeterKind::Mic, -30, 12}, kLevel{MeterKind::Level, -30, 12}, kGain{MeterKind::GainReduction, 0, 25}, kSwr{MeterKind::Swr, 1, 3};
Tint PowerTint(double watts) { return {MeterKind::Power, 0, watts > 12.0 ? 200.0 : 10.0}; }
QString Db(double v) { return v <= -30.0 ? QString("-") : QString::number(std::lround(v)); }
QString Watts(double w) { return w <= 0.0 ? QString("-") : QString::number(w, 'f', w < 20.0 ? 1 : 0) + " W"; }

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

void Bar(QPainter& p, const QRectF& track, double fraction, const Tint& tint) {
    p.fillRect(track, QColor(255, 255, 255, 35));
    FillMeterBar(p, track, fraction, tint.kind, tint.lo, tint.hi);
}

void Row(QPainter& p, double y, const QString& name, double fraction, const Tint& color, const QString& value) {
    Text(p, QRectF(8, y, 74, 18), Qt::AlignLeft | Qt::AlignVCenter, name, kDim, 12);
    Bar(p, QRectF(84, y + 5, 164, 8), fraction, color);
    Text(p, QRectF(250, y, 44, 18), Qt::AlignRight | Qt::AlignVCenter, value, kText, 12);
}

void Grouped(QPainter& p, const TxBoardData& d) {
    double y = 4;
    const auto head = [&](const char* title) {
        Text(p, QRectF(8, y, 280, 20), Qt::AlignLeft | Qt::AlignVCenter, title, kText, 13);
        p.fillRect(QRectF(8, y + 21, 284, 1), QColor(255, 255, 255, 40));
        y += 25;
    };
    const auto row = [&](const char* name, double fraction, const Tint& color, const QString& value) {
        Row(p, y, name, fraction, color, value);
        y += 22;
    };
    head("Voice in");
    row("Mic", Level(d.mic), kMic, Db(d.mic));
    row("EQ", Level(d.eq), kLevel, Db(d.eq));
    row("Leveler", Level(d.leveler), kLevel, Db(d.leveler));
    row("Lvlr gain", Gain(d.levelerGain), kGain, QString::number(d.levelerGain, 'f', 1));
    head("Processing");
    row("CFC avg", Level(d.cfcAvg), kLevel, Db(d.cfcAvg));
    row("CFC comp", Gain(d.cfcComp), kGain, QString::number(d.cfcComp, 'f', 1));
    row("Comp", Level(d.comp), kLevel, Db(d.comp));
    row("ALC", Level(d.alc), kLevel, Db(d.alc));
    row("ALC comp", Gain(d.alcComp), kGain, QString::number(d.alcComp, 'f', 1));
    head("Antenna");
    row("Power", Power(d.watts), PowerTint(d.watts), Watts(d.watts));
    row("SWR", Swr(d.swr), kSwr, QString::number(d.swr, 'f', 2));
}

void Chain(QPainter& p, const TxBoardData& d) {
    struct Stage { const char* name; double fraction; Tint color; QString value; double reduction; };
    const Stage stages[] = {
        {"Mic", Level(d.mic), kMic, Db(d.mic), -1},
        {"EQ", Level(d.eq), kLevel, Db(d.eq), -1},
        {"Lvl", Level(d.leveler), kLevel, Db(d.leveler), Gain(d.levelerGain)},
        {"CFC", Level(d.cfcAvg), kLevel, Db(d.cfcAvg), Gain(d.cfcComp)},
        {"Comp", Level(d.comp), kLevel, Db(d.comp), -1},
        {"ALC", Level(d.alc), kLevel, Db(d.alc), Gain(d.alcComp)},
        {"SWR", Swr(d.swr), kSwr, QString::number(d.swr, 'f', 1), -1},
    };
    Text(p, QRectF(8, 4, 284, 18), Qt::AlignLeft, "Voice goes left to right", kDim, 12);
    Text(p, QRectF(8, 4, 284, 18), Qt::AlignRight, Watts(d.watts), kText, 13);
    for (int i = 0; i < 7; ++i) {
        const double x = 8 + i * 41.0;
        const QRectF track(x + 7, 30, 26, 270);
        p.fillRect(track, QColor(255, 255, 255, 35));
        const double h = track.height() * stages[i].fraction;
        FillMeterBar(p, track, h / track.height(), stages[i].color.kind, stages[i].color.lo, stages[i].color.hi, true);
        if (stages[i].reduction > 0.0)   // how far this stage is turning your voice down, measured from the top
            p.fillRect(QRectF(track.left() - 3, track.top() + track.height() * stages[i].reduction - 2, track.width() + 6, 4), kAmber);
        Text(p, QRectF(x, 304, 40, 18), Qt::AlignCenter, stages[i].name, kDim, 12);
        Text(p, QRectF(x, 320, 40, 18), Qt::AlignCenter, stages[i].value, kText, 12);
    }
    Text(p, QRectF(8, 340, 284, 16), Qt::AlignCenter, "Amber marks show gain reduction", kDim, 10);
}

void Small(QPainter& p, double y, const TxBoardData& d) {
    Row(p, y, "EQ", Level(d.eq), kLevel, Db(d.eq));
    Row(p, y + 19, "Leveler", Level(d.leveler), kLevel, Db(d.leveler));
    Row(p, y + 38, "CFC", Level(d.cfcAvg), kLevel, Db(d.cfcAvg));
    Row(p, y + 57, "Comp", Level(d.comp), kLevel, Db(d.comp));
    Row(p, y + 76, "ALC comp", Gain(d.alcComp), kGain, QString::number(d.alcComp, 'f', 1));
}

void Big(QPainter& p, const TxBoardData& d) {
    const auto tile = [&](double x, double y, const char* name, const QString& value, double fraction, const Tint& color) {
        p.fillRect(QRectF(x, y, 140, 112), QColor(255, 255, 255, 22));
        Text(p, QRectF(x + 10, y + 8, 120, 18), Qt::AlignLeft, name, kDim, 13);
        Text(p, QRectF(x + 8, y + 34, 128, 40), Qt::AlignLeft | Qt::AlignVCenter, value, kText, 30);
        Bar(p, QRectF(x + 10, y + 88, 120, 9), fraction, color);
    };
    tile(8, 6, "Mic", d.mic <= -30 ? QString("-") : Db(d.mic) + " dB", Level(d.mic), kMic);
    tile(152, 6, "ALC", d.alc <= -30 ? QString("-") : Db(d.alc) + " dB", Level(d.alc), kLevel);
    tile(8, 124, "Power", Watts(d.watts), Power(d.watts), PowerTint(d.watts));
    tile(152, 124, "SWR", QString::number(d.swr, 'f', 2), Swr(d.swr), kSwr);
    Small(p, 248, d);
}

void Dials(QPainter& p, const TxBoardData& d) {
    const auto dial = [&](double cx, double cy, const char* name, const QString& value, double fraction, const Tint& color) {
        const QRectF arc(cx - 58, cy - 58, 116, 116);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(255, 255, 255, 40), 11, Qt::SolidLine, Qt::FlatCap));
        p.drawArc(arc, 0, 180 * 16);
        DrawMeterArc(p, arc, 11, fraction, color.kind, color.lo, color.hi);
        const double angle = 3.14159265358979 * (1.0 - fraction);
        p.setPen(QPen(kText, 2.5, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(cx, cy), QPointF(cx + 50 * std::cos(angle), cy - 50 * std::sin(angle)));
        p.setBrush(kText);
        p.drawEllipse(QPointF(cx, cy), 4, 4);
        Text(p, QRectF(cx - 70, cy + 5, 140, 18), Qt::AlignCenter, QString("%1  %2").arg(name, value), kText, 13);
    };
    dial(78, 72, "Mic", Db(d.mic), Level(d.mic), kMic);
    dial(222, 72, "ALC", Db(d.alc), Level(d.alc), kLevel);
    dial(78, 182, "Power", Watts(d.watts), Power(d.watts), PowerTint(d.watts));
    dial(222, 182, "SWR", QString::number(d.swr, 'f', 2), Swr(d.swr), kSwr);
    Small(p, 234, d);
}
} // namespace

TxMeterLook SavedTxMeterLook() {
    return static_cast<TxMeterLook>(std::clamp(QSettings().value("txMeters/look", 1).toInt(), 0, 4));
}

void AddTxMeterLookMenu(QMenu& menu, std::function<void()> changed) {
    auto* looks = menu.addMenu("Meter layout");
    looks->setToolTipsVisible(true);
    auto* group = new QActionGroup(looks);
    const char* names[] = {"Classic (separate meters)", "Grouped bars", "Signal chain", "Big readings", "Dials"};
    const char* tips[] = {"The separate meters, with your meter style.", "Every meter, grouped into voice in, processing and antenna.",
                          "Upright bars in the order your voice passes through, to see which stage is overdriving.",
                          "Mic, ALC, power and SWR large, the rest small.", "Needle dials for the main four, the rest as small bars."};
    for (int i = 0; i < 5; ++i) {
        QAction* action = looks->addAction(QString::fromLatin1(names[i]));
        action->setToolTip("<qt>" + QString::fromLatin1(tips[i]) + "</qt>");
        action->setCheckable(true);
        action->setChecked(i == static_cast<int>(SavedTxMeterLook()));
        group->addAction(action);
        QObject::connect(action, &QAction::triggered, looks, [i, changed] {
            if (i == static_cast<int>(SavedTxMeterLook())) return;
            QSettings().setValue("txMeters/look", i);
            for (QWidget* widget : QApplication::allWidgets()) {   // every HUD that shows the board, not only the TX meters' own
                if (auto* board = dynamic_cast<TxBoard*>(widget)) board->LookChanged();
            }
            if (changed) changed();
            if (Handler()) Handler()();
        });
    }
    AddMeterColourMenu(menu, {MeterKind::Mic, MeterKind::Level, MeterKind::GainReduction, MeterKind::Power, MeterKind::Swr});
}

void SetTxMeterLookHandler(std::function<void()> handler) { Handler() = std::move(handler); }

void SetTxBoardSource(std::function<TxBoardData()> source) { Source() = std::move(source); }

void PaintTxBoard(QPainter& p, const QSize& size, TxMeterLook look, const TxBoardData& data) {
    const double scale = std::min(size.width() / double(TxBoard::kDesignWidth), size.height() / double(TxBoard::DesignHeight(look)));
    if (!(scale > 0.0)) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.translate((size.width() - TxBoard::kDesignWidth * scale) / 2.0, 0.0);
    p.scale(scale, scale);
    switch (look) {
        case TxMeterLook::Chain: Chain(p, data); break;
        case TxMeterLook::Big: Big(p, data); break;
        case TxMeterLook::Dials: Dials(p, data); break;
        default: Grouped(p, data); break;
    }
    p.restore();
}

TxBoard::TxBoard(QWidget* parent) : QWidget(parent) {
    setAttribute(Qt::WA_TranslucentBackground);
    setToolTip("<qt>Your transmit meters: mic and processing levels, gain reduction, power and SWR. Right-click for another layout or other meter colours.</qt>");
    auto* timer = new QTimer(this);
    timer->setInterval(60);
    QObject::connect(timer, &QTimer::timeout, this, [this] { if (isVisible()) update(); });
    timer->start();
}

void TxBoard::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    const int wanted = width() * DesignHeight(SavedTxMeterLook()) / kDesignWidth;
    if (!_followWidth || wanted == height()) return;
    AfterResizeDrag(this, [this] {   // until then the picture is drawn evenly inside what room there is
        FitHeight();
        QTimer::singleShot(0, this, [this] {
            if (QWidget* top = window()) top->resize(top->width(), top->sizeHint().height());
        });
    });
}

void TxBoard::FitHeight() {
    setFixedHeight(width() * DesignHeight(SavedTxMeterLook()) / kDesignWidth);
    updateGeometry();
}

void TxBoard::SetHudHeight(int full) {
    _hudHeight = full;
    setFixedHeight(full * DesignHeight(SavedTxMeterLook()) / kDesignHeight);
    updateGeometry();
}

void TxBoard::LookChanged() {
    if (_hudHeight <= 0) return;   // in a window: the window fits the board itself
    SetHudHeight(_hudHeight);
    if (_refit) _refit();
}

void TxBoard::paintEvent(QPaintEvent*) {
    QPainter p(this);
    PaintTxBoard(p, size(), SavedTxMeterLook(), Source() ? Source()() : TxBoardData{});
}

} // namespace hl2::gui
