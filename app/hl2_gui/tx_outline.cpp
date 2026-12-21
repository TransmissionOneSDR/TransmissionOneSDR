#include "tx_outline.hpp"

#include <algorithm>
#include <cmath>

#include <QActionGroup>
#include <QDataStream>
#include <QFont>
#include <QFontMetrics>
#include <QIODevice>
#include <QLinearGradient>
#include <QLocale>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QStringList>

namespace hl2::gui {

namespace {
constexpr quint32 kMagic = 0x54584F31;   // "TXO1"
constexpr quint32 kMaxPoints = 65536;

const QColor kOutlineColor(255, 255, 255, 225);
const QColor kFillColor(79, 195, 247);
const QColor kSavedColor(255, 122, 217, 235);
}  // namespace

int TxSideOf(double lowOffsetHz, double highOffsetHz) {
    const double low = std::min(lowOffsetHz, highOffsetHz);
    const double high = std::max(lowOffsetHz, highOffsetHz);
    if (low >= 0.0 && high > 0.0) return 1;
    if (high <= 0.0 && low < 0.0) return -1;
    return 0;
}

std::optional<float> TxTrace::LevelAt(double offsetHz, int viewSide) const {
    if (Empty()) return std::nullopt;
    if (side != 0 && viewSide != 0 && side != viewSide) offsetHz = -offsetHz;
    if (offsetHz < loOffsetHz || offsetHz > hiOffsetHz) return std::nullopt;
    const double frac = (offsetHz - loOffsetHz) / (hiOffsetHz - loOffsetHz);
    const auto index = static_cast<size_t>(std::lround(frac * static_cast<double>(db.size() - 1)));
    const float level = db[std::min(index, db.size() - 1)];
    if (!std::isfinite(level)) return std::nullopt;
    return level;
}

QByteArray TxTrace::Serialize() const {
    QByteArray bytes;
    if (Empty()) return bytes;
    QDataStream out(&bytes, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);
    out << kMagic << loOffsetHz << hiOffsetHz << static_cast<qint32>(side) << static_cast<quint32>(db.size());
    for (float v : db) out << v;
    return bytes;
}

TxTrace TxTrace::Parse(const QByteArray& bytes) {
    QDataStream in(bytes);
    in.setVersion(QDataStream::Qt_6_0);
    quint32 magic = 0, count = 0;
    qint32 side = 0;
    TxTrace trace;
    in >> magic >> trace.loOffsetHz >> trace.hiOffsetHz >> side >> count;
    if (in.status() != QDataStream::Ok || magic != kMagic || count == 0 || count > kMaxPoints) return {};
    trace.side = std::clamp(static_cast<int>(side), -1, 1);
    trace.db.reserve(count);
    for (quint32 i = 0; i < count; ++i) {
        float v = 0.0f;
        in >> v;
        trace.db.push_back(v);
    }
    if (in.status() != QDataStream::Ok || trace.Empty()) return {};
    return trace;
}

void TxVoiceOutline::SetKeyed(bool keyed, qint64 nowMs) {
    if (keyed == _keyed) return;
    _keyed = keyed;
    if (keyed) {
        if (_unkeyedAt < 0 || nowMs - _unkeyedAt > kSameOverMs) _newOver = true;
        _keyedAt = nowMs;
    } else {
        _unkeyedAt = nowMs;
    }
}

void TxVoiceOutline::Add(const std::vector<float>& db, double loOffsetHz, double hiOffsetHz, int side, qint64 nowMs) {
    if (!_keyed || nowMs - _keyedAt < kSettleMs || db.empty() || !(hiOffsetHz > loOffsetHz)) return;
    const bool sameShape = _trace.db.size() == db.size() && std::abs(_trace.loOffsetHz - loOffsetHz) < 1.0 &&
                           std::abs(_trace.hiOffsetHz - hiOffsetHz) < 1.0 && _trace.side == side;
    if (_newOver || !sameShape) {
        _trace = TxTrace{db, loOffsetHz, hiOffsetHz, side};
        _newOver = false;
        return;
    }
    for (size_t i = 0; i < db.size(); ++i) {
        if (std::isfinite(db[i]) && (!std::isfinite(_trace.db[i]) || db[i] > _trace.db[i])) _trace.db[i] = db[i];
    }
}

void TxVoiceOutline::Clear() {
    _trace = {};
    _newOver = true;
}

TxViewOptions TxViewOptions::Load(const QSettings& settings) {
    TxViewOptions o;
    o.keepOutline = settings.value("txSpectrum/keepOutline", true).toBool();
    o.fillOutline = settings.value("txSpectrum/fillOutline", true).toBool();
    o.showLive = settings.value("txSpectrum/showLive", true).toBool();
    o.showReadout = settings.value("txSpectrum/showReadout", true).toBool();
    o.showKey = settings.value("txSpectrum/showKey", true).toBool();
    return o;
}

void TxViewOptions::Save(QSettings& settings) const {
    settings.setValue("txSpectrum/keepOutline", keepOutline);
    settings.setValue("txSpectrum/fillOutline", fillOutline);
    settings.setValue("txSpectrum/showLive", showLive);
    settings.setValue("txSpectrum/showReadout", showReadout);
    settings.setValue("txSpectrum/showKey", showKey);
}

void InsertTxSpectrumChoices(QMenu& menu, QAction* before, const TxMenuState& state, const TxMenuHooks& hooks) {
    menu.setToolTipsVisible(true);
    {
        auto* looks = new QMenu("Look", &menu);
        looks->setToolTipsVisible(true);
        menu.insertMenu(before, looks);
        auto* group = new QActionGroup(looks);
        const char* names[] = {"Instrument with waterfall", "Trace and waterfall", "Audio analyser with meters", "Clean and compact"};
        const char* tips[] = {"Readings across the top, dB and audio frequency figures, filter handles and a waterfall of your signal.",
                              "The spectrum with a waterfall of your signal under it.",
                              "Your voice as bars across the transmit passband, with Mic, ALC and SWR meters.",
                              "Just the shape of your signal and its width."};
        for (int i = 0; i < 4; ++i) {
            QAction* action = looks->addAction(QString::fromLatin1(names[i]));
            action->setToolTip("<qt>" + QString::fromLatin1(tips[i]) + "</qt>");
            action->setCheckable(true);
            action->setChecked(i == state.look);
            group->addAction(action);
            QObject::connect(action, &QAction::triggered, looks, [h = hooks.look, i] { if (h) h(i); });
        }
        menu.insertSeparator(before);
    }
    const auto add = [&menu, before](const QString& text, const char* name, const QString& tip) {
        auto* action = new QAction(text, &menu);
        action->setObjectName(QString::fromLatin1(name));
        action->setToolTip("<qt>" + tip + "</qt>");
        menu.insertAction(before, action);
        return action;
    };

    QAction* save = add("Save outline to compare", "txSave", "Keeps this outline as a dashed line, to lay the next overs over it.");
    save->setEnabled(state.haveOutline);
    QObject::connect(save, &QAction::triggered, &menu, [h = hooks.save] { if (h) h(); });
    QAction* removeSaved = add("Remove saved outline", "txRemoveSaved", "Takes the dashed saved line away.");
    removeSaved->setEnabled(state.haveSaved);
    QObject::connect(removeSaved, &QAction::triggered, &menu, [h = hooks.removeSaved] { if (h) h(); });
    QAction* clear = add("Clear outline now", "txClear", "Starts the voice outline again.");
    clear->setEnabled(state.haveOutline);
    QObject::connect(clear, &QAction::triggered, &menu, [h = hooks.clear] { if (h) h(); });
    menu.insertSeparator(before);

    const auto tick = [&](const QString& text, const char* name, const QString& tip, bool TxViewOptions::* field) {
        QAction* action = add(text, name, tip);
        action->setCheckable(true);
        action->setChecked(state.options.*field);
        QObject::connect(action, &QAction::triggered, &menu, [h = hooks.options, options = state.options, field](bool on) mutable {
            options.*field = on;
            if (h) h(options);
        });
        return action;
    };
    tick("Keep voice outline", "txKeepOutline",
         "Holds the highest level at every frequency while you talk, and leaves it on screen after you stop. The next over starts it again.",
         &TxViewOptions::keepOutline);
    tick("Fill under the outline", "txFillOutline", "Shades the area under the voice outline.", &TxViewOptions::fillOutline)
        ->setEnabled(state.options.keepOutline);
    tick("Show live trace", "txShowLive", "The moving trace. Off leaves only the outlines.", &TxViewOptions::showLive);
    tick("Mouse readout", "txShowReadout", "Point at the spectrum to read the audio frequency and level there.", &TxViewOptions::showReadout);
    tick("Status and colour key", "txShowKey", "The ON AIR line in the corner and which colour is which.", &TxViewOptions::showKey);
    menu.insertSeparator(before);

    auto* sub = new QMenu("Width display", &menu);
    menu.insertMenu(before, sub);
    auto* group = new QActionGroup(sub);
    const char* names[] = {"Preset pills", "Nested bands", "Slider track"};
    for (int i = 0; i < 3; ++i) {
        QAction* action = sub->addAction(QString::fromLatin1(names[i]));
        action->setCheckable(true);
        action->setChecked(i == state.widthStyle);
        group->addAction(action);
        QObject::connect(action, &QAction::triggered, sub, [h = hooks.widthStyle, i] { if (h) h(i); });
    }
    QAction* zoom = add("Reset zoom", "txResetZoom", "Back to the whole width. The mouse wheel zooms.");
    zoom->setEnabled(state.zoomed);
    QObject::connect(zoom, &QAction::triggered, &menu, [h = hooks.resetZoom] { if (h) h(); });
}

QString TxAudioHzText(double offsetHz, int side) {
    const double hz = side == 0 ? std::abs(offsetHz) : offsetHz * side;
    return QLocale(QLocale::English).toString(static_cast<int>(std::lround(hz))) + " Hz";
}

QStringList TxReadoutLines(const TxOverlay& o) {
    QStringList lines;
    if (!o.pointer || !o.options.showReadout || o.area.width() <= 0 || !(o.viewHiOffsetHz > o.viewLoOffsetHz)) return lines;
    const double offset = o.viewLoOffsetHz + (o.pointer->x() + 0.5) / o.area.width() * (o.viewHiOffsetHz - o.viewLoOffsetHz);
    const auto db = [](float v) { return QString::number(static_cast<int>(std::lround(v))) + " dB"; };
    lines << TxAudioHzText(offset, o.side);
    if (o.liveDb) lines << "Now " + db(*o.liveDb);
    std::optional<float> outline;
    if (o.outline && o.options.keepOutline) outline = o.outline->LevelAt(offset, o.side);
    if (outline) lines << "Outline " + db(*outline);
    if (o.saved) {
        if (const auto saved = o.saved->LevelAt(offset, o.side)) {
            lines << "Saved " + db(*saved);
            if (outline) {
                const int change = static_cast<int>(std::lround(*outline - *saved));
                lines << QString("Change %1%2 dB").arg(change > 0 ? "+" : "").arg(change);
            }
        }
    } else if (outline) {
        lines << "Right-click to compare";
    }
    return lines;
}

namespace {
// The trace as a line across the view, broken wherever it has no data.
std::vector<QPolygonF> Lines(const TxTrace& trace, const TxOverlay& o) {
    std::vector<QPolygonF> runs;
    QPolygonF run;
    const int w = o.area.width();
    const double span = o.viewHiOffsetHz - o.viewLoOffsetHz;
    const float range = std::max(1e-3f, o.maxDb - o.minDb);
    for (int x = 0; x < w; ++x) {
        const auto level = trace.LevelAt(o.viewLoOffsetHz + (x + 0.5) / w * span, o.side);
        if (!level) {
            if (run.size() > 1) runs.push_back(run);
            run.clear();
            continue;
        }
        const float db = std::clamp(*level, o.minDb, o.maxDb);
        run << QPointF(x + 0.5, o.area.height() - (db - o.minDb) / range * o.area.height());
    }
    if (run.size() > 1) runs.push_back(run);
    return runs;
}

// A word or two on a small dark tag, so it reads on any background, including a see-through HUD. Returns the tag's right edge.
int Tag(QPainter& p, int x, int y, const QString& text, const QColor& mark, bool dot, bool dashed) {
    const QFontMetrics fm(p.font());
    const int markW = dot ? 8 : 16;
    const QRect box(x, y, fm.horizontalAdvance(text) + markW + 16, fm.height() + 4);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(6, 14, 22, 175));
    p.drawRoundedRect(box, 5, 5);
    const int mid = box.center().y() + 1;
    if (dot) {
        p.setBrush(mark);
        p.drawEllipse(QPointF(box.left() + 10, mid), 4, 4);
    } else {
        p.setPen(QPen(mark, 2, dashed ? Qt::DashLine : Qt::SolidLine));
        p.drawLine(box.left() + 6, mid, box.left() + 6 + markW, mid);
    }
    p.setPen(QColor(235, 244, 255));
    p.drawText(box.adjusted(markW + 11, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, text);
    return box.right() + 1;
}
}  // namespace

void PaintTxOverlay(QPainter& painter, const TxOverlay& o) {
    if (o.area.width() < 2 || o.area.height() < 2 || !(o.viewHiOffsetHz > o.viewLoOffsetHz)) return;
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setClipRect(QRect(QPoint(0, 0), o.area));

    const bool outline = o.options.keepOutline && o.outline && !o.outline->Empty();
    const bool saved = o.saved && !o.saved->Empty();
    if (outline) {
        const auto runs = Lines(*o.outline, o);
        if (o.options.fillOutline) {
            QLinearGradient fill(0, 0, 0, o.area.height());
            QColor top = kFillColor, bottom = kFillColor;
            top.setAlpha(110);
            bottom.setAlpha(14);
            fill.setColorAt(0.0, top);
            fill.setColorAt(1.0, bottom);
            for (const QPolygonF& run : runs) {
                QPainterPath path;
                path.moveTo(run.first().x(), o.area.height());
                for (const QPointF& point : run) path.lineTo(point);
                path.lineTo(run.last().x(), o.area.height());
                path.closeSubpath();
                painter.fillPath(path, fill);
            }
        }
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(kOutlineColor, 1.4));
        for (const QPolygonF& run : runs) painter.drawPolyline(run);
    }
    if (saved) {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(kSavedColor, 1.6, Qt::DashLine));
        for (const QPolygonF& run : Lines(*o.saved, o)) painter.drawPolyline(run);
    }

    QFont font = painter.font();
    font.setPixelSize(11);
    font.setBold(true);
    painter.setFont(font);
    if (o.options.showKey) {
        int x = 6;
        if (o.state == TxState::OnAir) x = Tag(painter, x, 5, "ON AIR", QColor(255, 70, 70), true, false) + 5;
        else if (o.state == TxState::Tune) x = Tag(painter, x, 5, "TUNE", QColor(255, 176, 32), true, false) + 5;
        if (outline) x = Tag(painter, x, 5, o.state == TxState::OnAir ? "This over" : "Last over", kOutlineColor, false, false) + 5;
        if (saved) Tag(painter, x, 5, "Saved", kSavedColor, false, true);
    }

    const QStringList lines = TxReadoutLines(o);
    if (!lines.isEmpty()) {
        const int px = o.pointer->x();
        painter.setPen(QPen(QColor(255, 255, 255, 150), 1, Qt::DotLine));
        painter.drawLine(px, 0, px, o.area.height());
        const QFontMetrics fm(font);
        int textW = 0;
        for (const QString& line : lines) textW = std::max(textW, fm.horizontalAdvance(line));
        const int lineH = fm.height() + 1;
        // A short spectrum shows as many lines as fit, the frequency first.
        const int shown = std::clamp((o.area.height() - 10) / lineH, 1, static_cast<int>(lines.size()));
        QRect box(px + 10, o.pointer->y() - 10, textW + 16, shown * lineH + 8);
        if (box.right() >= o.area.width()) box.moveRight(px - 10);
        box.moveLeft(std::max(0, box.left()));
        box.moveTop(std::clamp(box.top(), 0, std::max(0, o.area.height() - box.height())));
        painter.setPen(QPen(QColor(79, 195, 247, 190), 1));
        painter.setBrush(QColor(6, 14, 22, 225));
        painter.drawRoundedRect(box, 6, 6);
        for (int i = 0; i < shown; ++i) {
            const QString& line = lines[i];
            painter.setPen(line.startsWith("Saved") ? kSavedColor : line.startsWith("Right-click") ? QColor(150, 170, 188)
                                                    : i == 0 ? QColor(255, 216, 112) : QColor(235, 244, 255));
            painter.drawText(box.left() + 8, box.top() + 4 + i * lineH + fm.ascent(), line);
        }
    }
    painter.restore();
}

} // namespace hl2::gui
