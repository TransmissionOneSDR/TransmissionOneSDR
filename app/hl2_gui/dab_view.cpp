#include "dab_view.hpp"

#include <algorithm>

#include <QAction>
#include <QActionGroup>
#include <QLinearGradient>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <QSettings>
#include <QTimer>
#include <QWheelEvent>

namespace hl2::gui {

QString DabInitials(const QString& name) {
    const QStringList words = name.split(QRegularExpression("[^A-Za-z0-9]+"), Qt::SkipEmptyParts);
    if (words.isEmpty()) return "?";
    if (words.size() == 1) return words[0].left(2).toUpper();
    const QString& last = words.last();
    bool number = false;
    last.toInt(&number);
    if (number) return (words[words.size() - 2].left(1) + last.left(2)).toUpper();   // "Radio 4" -> R4
    return (words[0].left(1) + words[1].left(1)).toUpper();
}

QColor DabColour(const QString& name) {
    std::uint32_t h = 2166136261u;
    for (const QChar c : name.simplified().toLower()) h = (h ^ c.unicode()) * 16777619u;
    return QColor::fromHsv(static_cast<int>(h % 360u), 150, 190);
}

QString DabGenre(int programType) {
    static const char* const kTypes[] = {"", "News", "Current affairs", "Information", "Sport", "Education", "Drama", "Culture", "Science", "Talk",
                                         "Pop music", "Rock music", "Easy listening", "Light classical", "Classical", "Other music", "Weather", "Finance",
                                         "Children's", "Factual", "Religion", "Phone-in", "Travel", "Leisure", "Jazz", "Country", "National music",
                                         "Oldies", "Folk", "Documentary"};
    return programType > 0 && programType < static_cast<int>(std::size(kTypes)) ? QString(kTypes[programType]) : QString();
}

DabLink& DabBoardLink() {
    static DabLink link;
    return link;
}

QStringList DabLookNames() { return {"Station list", "Station tiles", "Vintage tuner", "Big picture"}; }
int DabLook() { return std::clamp(QSettings().value("dab/look", 0).toInt(), 0, 3); }
void SetDabLook(int look) { QSettings().setValue("dab/look", std::clamp(look, 0, 3)); }

void AddDabLookActions(QMenu& menu) {
    menu.addSection("Look");
    auto* group = new QActionGroup(&menu);
    const QStringList names = DabLookNames();
    for (int i = 0; i < names.size(); ++i) {
        QAction* action = menu.addAction(names[i]);
        action->setCheckable(true);
        action->setChecked(i == DabLook());
        action->setToolTip("Changes how DAB Radio looks, in this window and on its HUD.");
        group->addAction(action);
        QObject::connect(action, &QAction::triggered, &menu, [i] { SetDabLook(i); });
    }
    menu.setToolTipsVisible(true);
}

namespace {

const QColor kInk(236, 238, 242), kDim(150, 158, 170), kAccent(0xdb, 0x68, 0x33), kBack(14, 16, 22);

void Font(QPainter& p, int pixels, bool bold = false, const char* family = "Segoe UI") {
    QFont f(family);
    f.setPixelSize(pixels);
    f.setBold(bold);
    p.setFont(f);
}
void Box(QPainter& p, const QRectF& r, const QBrush& brush, double radius) {
    p.setPen(Qt::NoPen);
    p.setBrush(brush);
    p.drawRoundedRect(r, radius, radius);
}
void Say(QPainter& p, const QRectF& r, const QString& text, const QColor& colour, int flags = Qt::AlignLeft | Qt::AlignVCenter) {
    p.setPen(colour);
    p.drawText(r, flags, (flags & Qt::TextWordWrap) ? text : p.fontMetrics().elidedText(text, Qt::ElideRight, static_cast<int>(r.width())));
}
void Badge(QPainter& p, const QRectF& r, const QString& name, double radius) {
    QLinearGradient fill(r.topLeft(), r.bottomRight());
    fill.setColorAt(0.0, DabColour(name).lighter(125));
    fill.setColorAt(1.0, DabColour(name).darker(165));
    Box(p, r, fill, radius);
    Font(p, std::max(10, static_cast<int>(r.height() * 0.38)), true);
    Say(p, r, DabInitials(name), Qt::white, Qt::AlignCenter);
}
/// The station's slideshow picture in `r`, else its badge.
void Art(QPainter& p, const QRectF& r, const DabNowPlaying& now, double radius) {
    if (now.picture.isNull()) {
        Badge(p, r, now.station.isEmpty() ? QString("DAB") : now.station, radius);
        return;
    }
    QPainterPath clip;
    clip.addRoundedRect(r, radius, radius);
    p.save();
    p.setClipPath(clip);
    p.fillRect(r, Qt::black);
    const QSizeF fitted = QSizeF(now.picture.size()).scaled(r.size(), Qt::KeepAspectRatio);
    p.drawImage(QRectF(r.center().x() - fitted.width() / 2, r.center().y() - fitted.height() / 2, fitted.width(), fitted.height()), now.picture);
    p.restore();
}
QString Title(const DabNowPlaying& now) { return now.station.isEmpty() ? QString("Choose a station") : now.station; }
QStringList Chips(const DabNowPlaying& now) {
    QStringList chips;
    if (!now.genre.isEmpty()) chips << now.genre;
    if (now.playing && now.bitRate > 0) chips << (now.dabPlus ? "DAB+" : "DAB") << QString("%1 kbit/s").arg(now.bitRate);
    if (now.playing && now.sampleRate > 0) chips << (now.stereo ? "Stereo" : "Mono") << QString("%1 kHz").arg(now.sampleRate / 1000.0, 0, 'g', 3);
    return chips;
}
QString Where(const DabNowPlaying& now) { return now.ensemble.isEmpty() ? now.channel : now.ensemble + "   " + now.channel; }
QString ProgrammeText(const DabBoardData& d) {
    if (!d.now.text.isEmpty()) return d.now.text;
    return d.now.playing ? QString("The station's programme text appears here.") : d.status;
}

using Hits = std::vector<std::pair<QRectF, int>>;

// ---- Station list, with what is playing beside it ------------------------------------------------------------------------------------
void PaintList(QPainter& p, const DabBoardData& d, int first, Hits& hits) {
    for (int k = 0; k < 12 && first + k < static_cast<int>(d.stations.size()); ++k) {
        const DabStation& s = d.stations[static_cast<std::size_t>(first + k)];
        const QRectF r(12, 12 + k * 51.0, 264, 48);
        hits.emplace_back(r, s.id);
        Box(p, r, s.playing ? QColor(0xdb, 0x68, 0x33, 70) : QColor(255, 255, 255, 12), 8);
        Badge(p, {r.left() + 6, r.top() + 5, 38, 38}, s.name, 8);
        Font(p, 15, true);
        Say(p, {r.left() + 54, r.top() + 5, 204, 20}, s.name, kInk);
        Font(p, 12);
        Say(p, {r.left() + 54, r.top() + 25, 204, 18}, "Channel " + s.channel + (s.playing ? "  -  playing" : ""), kDim);
    }
    const DabNowPlaying& now = d.now;
    const QRectF panel(288, 12, 600, 610);
    Box(p, panel, QColor(22, 25, 33), 12);
    if (!now.station.isEmpty()) {
        QColor top = DabColour(now.station);
        top.setAlpha(70);
        QLinearGradient wash(0, 12, 0, 232);
        wash.setColorAt(0.0, top);
        top.setAlpha(0);
        wash.setColorAt(1.0, top);
        Box(p, panel, wash, 12);
    }
    Art(p, {306, 30, 216, 216}, now, 10);
    const double x = 540, w = 330;
    Font(p, 12, true);
    Say(p, {x, 30, w, 18}, now.playing ? "NOW PLAYING" : "NOT PLAYING", now.playing ? kAccent : kDim);
    Font(p, 30, true);
    Say(p, {x, 54, w, 40}, Title(now), kInk);
    double cx = x, y = 104;
    Font(p, 13);
    for (const QString& chip : Chips(now)) {
        const double cw = p.fontMetrics().horizontalAdvance(chip) + 18;
        if (cx + cw > x + w && cx > x) {
            cx = x;
            y += 30;
        }
        Box(p, {cx, y, cw, 24}, QColor(255, 255, 255, 24), 12);
        Say(p, {cx, y, cw, 24}, chip, kInk, Qt::AlignCenter);
        cx += cw + 8;
    }
    Font(p, 14);
    Say(p, {x, y + 38, w, 20}, now.ensemble, kDim);
    Say(p, {x, y + 58, w, 20}, now.channel, kDim);
    Box(p, {306, 262, 564, 92}, QColor(255, 255, 255, 14), 10);
    Font(p, 18);
    Say(p, {320, 270, 536, 76}, ProgrammeText(d), now.text.isEmpty() ? kDim : kInk, Qt::AlignVCenter | Qt::AlignLeft | Qt::TextWordWrap);
    Font(p, 13);
    if (!now.earlier.isEmpty()) Say(p, {306, 366, 564, 18}, "Earlier", kDim);
    for (int i = 0; i < std::min<int>(7, static_cast<int>(now.earlier.size())); ++i) Say(p, {306, 388.0 + i * 20, 564, 20}, now.earlier[i].simplified(), kDim);
    const auto meter = [&](double row, const QString& label, int value, int full, const QString& reading) {
        Font(p, 13);
        Say(p, {306, row, 110, 20}, label, kDim);
        const QRectF bar(420, row + 6, 376, 8);
        Box(p, bar, QColor(255, 255, 255, 20), 4);
        if (value > 0) {
            const double share = std::clamp(static_cast<double>(value) / full, 0.0, 1.0);
            Box(p, {bar.left(), bar.top(), std::max(8.0, bar.width() * share), bar.height()},
                share > 0.66 ? QColor(0x4c, 0xc3, 0x6e) : (share > 0.33 ? QColor(0xe0, 0xb0, 0x3c) : QColor(0xd9, 0x4f, 0x3f)), 4);
        }
        Say(p, {804, row, 66, 20}, value >= 0 ? reading : QString("-"), kInk, Qt::AlignRight | Qt::AlignVCenter);
    };
    meter(532, "Signal", now.snrDb, 25, QString("%1 dB").arg(now.snrDb));
    meter(560, "Station list data", now.signalData, 100, QString("%1 %").arg(now.signalData));
    meter(588, "Audio quality", now.audioFrames, 100, QString("%1 %").arg(now.audioFrames));
}

// ---- Tiles, with a playing bar -------------------------------------------------------------------------------------------------------
void PaintTiles(QPainter& p, const DabBoardData& d, int first, Hits& hits) {
    Font(p, 22, true);
    Say(p, {24, 14, 400, 34}, "DAB Radio", kInk);
    Font(p, 13);
    Say(p, {430, 14, 446, 34}, d.now.channel + (d.now.snrDb >= 0 ? QString("   Signal %1 dB").arg(d.now.snrDb) : QString()), kDim, Qt::AlignRight | Qt::AlignVCenter);
    for (int k = 0; k < 12 && first + k < static_cast<int>(d.stations.size()); ++k) {
        const DabStation& s = d.stations[static_cast<std::size_t>(first + k)];
        const QRectF r(24 + (k % 4) * 216, 62 + (k / 4) * 148, 204, 136);
        hits.emplace_back(r, s.id);
        Box(p, r, s.playing ? QColor(0xdb, 0x68, 0x33, 80) : QColor(255, 255, 255, 14), 12);
        if (s.playing) {
            p.setPen(QPen(kAccent, 2));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(r, 12, 12);
        }
        Badge(p, {r.center().x() - 36, r.top() + 14, 72, 72}, s.name, 14);
        Font(p, 14, true);
        Say(p, {r.left() + 6, r.top() + 96, r.width() - 12, 24}, s.name, kInk, Qt::AlignCenter);
    }
    Box(p, {24, 516, 852, 104}, QColor(30, 34, 44), 14);
    Art(p, {38, 530, 76, 76}, d.now, 10);
    Font(p, 22, true);
    Say(p, {130, 528, 730, 30}, Title(d.now), kInk);
    Font(p, 14);
    Say(p, {130, 562, 730, 22}, ProgrammeText(d).simplified(), kInk);
    Font(p, 12);
    Say(p, {130, 588, 730, 18}, Chips(d.now).join("   "), kDim);
}

// ---- A vintage tuner -----------------------------------------------------------------------------------------------------------------
void PaintVintage(QPainter& p, const DabBoardData& d, int first, Hits& hits) {
    QLinearGradient wood(0, 0, 0, 640);
    wood.setColorAt(0, QColor(92, 56, 32));
    wood.setColorAt(1, QColor(48, 28, 16));
    Box(p, {0, 0, 900, 640}, wood, 14);
    const QColor cream(245, 230, 196), brown(70, 45, 20), green(160, 240, 130);
    QLinearGradient glass(0, 30, 0, 190);
    glass.setColorAt(0, QColor(255, 240, 205));
    glass.setColorAt(1, QColor(232, 201, 140));
    Box(p, {30, 28, 840, 160}, glass, 16);
    Font(p, 13, true);
    Say(p, {30, 40, 840, 20}, "BAND III  -  DAB CHANNELS", brown, Qt::AlignCenter);
    const int count = static_cast<int>(d.channels.size());
    const double step = count > 1 ? 780.0 / (count - 1) : 0.0;
    for (int i = 0; i < count; ++i) {
        const double x = 60 + i * step;
        p.fillRect(QRectF(x, 112, 2, i % 4 == 0 ? 36 : 18), brown);
        if (i % 4 == 0) {
            Font(p, 15, true);
            Say(p, {x - 25, 74, 50, 22}, d.channels[static_cast<std::size_t>(i)].first, brown, Qt::AlignCenter);
        }
    }
    if (count > 0) p.fillRect(QRectF(59 + d.channelIndex * step, 100, 4, 76), QColor(190, 40, 30));
    Box(p, {30, 204, 840, 170}, QColor(22, 30, 16), 12);
    Font(p, 36, true, "Consolas");
    Say(p, {52, 220, 796, 46}, Title(d.now).toUpper(), green);
    Font(p, 19, false, "Consolas");
    Say(p, {52, 272, 796, 62}, ProgrammeText(d), green, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap);
    Font(p, 14, false, "Consolas");
    Say(p, {52, 340, 796, 22}, Where(d.now) + "   " + Chips(d.now).join("  "), green.darker(130));
    for (int k = 0; k < 12 && first + k < static_cast<int>(d.stations.size()); ++k) {
        const DabStation& s = d.stations[static_cast<std::size_t>(first + k)];
        const QRectF r(30 + (k % 4) * 212, 392 + (k / 4) * 58, 204, 48);
        hits.emplace_back(r, s.id);
        Box(p, r, s.playing ? kAccent : cream, 8);
        Font(p, 14, true);
        Say(p, r.adjusted(6, 0, -6, 0), s.name, s.playing ? QColor(Qt::white) : brown, Qt::AlignCenter);
    }
    Font(p, 13, true);
    Say(p, {30, 578, 100, 30}, "SIGNAL", cream);
    const int lit = std::clamp(d.now.snrDb, 0, 20);
    for (int i = 0; i < 20; ++i) Box(p, {130.0 + i * 20, 582, 14, 22}, i < lit ? QColor(240, 190, 80) : QColor(255, 255, 255, 40), 3);
}

// ---- The picture fills the window, the stations run along the bottom -----------------------------------------------------------------
void PaintBig(QPainter& p, const DabBoardData& d, int first, Hits& hits) {
    const QColor c = DabColour(d.now.station.isEmpty() ? QString("DAB") : d.now.station);
    QLinearGradient back(0, 0, 900, 640);
    back.setColorAt(0, c.darker(140));
    back.setColorAt(1, QColor(10, 12, 18));
    Box(p, {0, 0, 900, 640}, back, 14);
    p.save();
    p.setClipRect(QRectF(0, 0, 900, 490));
    p.setPen(Qt::NoPen);
    for (int i = 0; i < 6; ++i) {
        p.setBrush(QColor(255, 255, 255, 10));
        p.drawEllipse(QPointF(710, 200), 60.0 + i * 55, 60.0 + i * 55);
    }
    p.restore();
    Art(p, {600, 90, 220, 220}, d.now, d.now.picture.isNull() ? 110 : 14);
    Font(p, 13, true);
    Say(p, {48, 80, 500, 20}, (d.now.playing ? QString("NOW PLAYING") : QString("NOT PLAYING")) + (d.now.genre.isEmpty() ? QString() : "  -  " + d.now.genre.toUpper()),
        QColor(255, 255, 255, 190));
    Font(p, 58, true);
    Say(p, {44, 108, 540, 78}, Title(d.now), Qt::white);
    Font(p, 24);
    Say(p, {48, 200, 500, 150}, ProgrammeText(d), kInk, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap);
    Font(p, 14);
    Say(p, {48, 370, 800, 22}, Where(d.now) + "   " + Chips(d.now).join("   "), QColor(255, 255, 255, 170));
    for (int i = 0; i < static_cast<int>(d.levels.size()) && i < 28; ++i) {
        const double h = 4 + 66 * std::clamp(static_cast<double>(d.levels[static_cast<std::size_t>(i)]), 0.0, 1.0);
        Box(p, {48.0 + i * 29, 470 - h, 18, h}, QColor(255, 255, 255, 60), 4);
    }
    p.fillRect(QRectF(0, 490, 900, 134), QColor(0, 0, 0, 130));
    for (int k = 0; k < 8 && first + k < static_cast<int>(d.stations.size()); ++k) {
        const DabStation& s = d.stations[static_cast<std::size_t>(first + k)];
        const double x = 24 + k * 108;
        const QRectF r(x - 4, 498, 100, 122);
        hits.emplace_back(r, s.id);
        if (s.playing) Box(p, r, QColor(255, 255, 255, 40), 10);
        Badge(p, {x + 10, 508, 72, 72}, s.name, 36);
        Font(p, 12, true);
        Say(p, {x, 584, 92, 34}, s.name, kInk, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap);
    }
}

} // namespace

DabBoard::DabBoard(QWidget* parent) : QWidget(parent) {
    setMinimumSize(360, 256);
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this] { Refresh(); });
    timer->start(200);
}

void DabBoard::Refresh() {
    if (!isVisible() || !DabBoardLink().data) return;
    _data = DabBoardLink().data();
    update();
}

void DabBoard::Show(const DabBoardData& data) {
    _data = data;
    update();
}

QRectF DabBoard::Canvas() const {
    const QSizeF fitted = QSizeF(900, 640).scaled(QSizeF(size()), Qt::KeepAspectRatio);
    return {(width() - fitted.width()) / 2.0, (height() - fitted.height()) / 2.0, fitted.width(), fitted.height()};
}

void DabBoard::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    const QRectF canvas = Canvas();
    p.translate(canvas.topLeft());
    p.scale(canvas.width() / 900.0, canvas.width() / 900.0);
    const int look = DabLook();
    _perRow = look == 1 || look == 2 ? 4 : 1;
    _perPage = look == 3 ? 8 : 12;
    const int count = static_cast<int>(_data.stations.size());
    const int most = std::max(0, (count - _perPage + _perRow - 1) / _perRow * _perRow);
    _first = std::clamp(_first - _first % _perRow, 0, most);
    _hits.clear();
    Box(p, {0, 0, 900, 640}, kBack, 14);
    if (look == 1) PaintTiles(p, _data, _first, _hits);
    else if (look == 2) PaintVintage(p, _data, _first, _hits);
    else if (look == 3) PaintBig(p, _data, _first, _hits);
    else PaintList(p, _data, _first, _hits);
    if (count > _perPage) {
        Font(p, 11);
        Say(p, {600, 624, 288, 15}, QString("Scroll for more: %1 to %2 of %3").arg(_first + 1).arg(std::min(count, _first + _perPage)).arg(count),
            look == 2 ? QColor(245, 230, 196) : kDim, Qt::AlignRight | Qt::AlignVCenter);
    }
}

void DabBoard::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        const QRectF canvas = Canvas();
        const QPointF at = (event->position() - canvas.topLeft()) * (900.0 / canvas.width());
        for (const auto& [rect, id] : _hits) {
            if (!rect.contains(at)) continue;
            if (DabBoardLink().choose) DabBoardLink().choose(id);
            event->accept();
            return;
        }
    }
    QWidget::mousePressEvent(event);   // nothing there: a HUD can be dragged by it
}

void DabBoard::wheelEvent(QWheelEvent* event) {
    _first += event->angleDelta().y() < 0 ? _perRow : -_perRow;
    update();
    event->accept();
}

} // namespace hl2::gui
