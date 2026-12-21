#include "dx_board.hpp"

#include <algorithm>
#include <cmath>

#include <QAction>
#include <QActionGroup>
#include <QColorDialog>
#include <QIcon>
#include <QPixmap>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <QTimer>
#include <QWheelEvent>

namespace hl2::gui {

namespace {
constexpr int kDesignWidth = 420;
const QColor kText(235, 244, 255), kDim(160, 178, 194), kAmber(255, 190, 70), kGreen(40, 190, 135), kBlue(55, 138, 221);

struct ColourChoice {
    const char* key;
    const char* name;
    QColor builtIn;
};
const ColourChoice kColours[] = {{"newCountry", "New country", kAmber},       {"newStation", "New station", kGreen}, {"spot", "Spot text", kText},
                                 {"older", "Older spots and details", kDim}, {"tuned", "Where you are, and RX tab", kBlue}};
const ColourChoice& Choice(DxColour which) { return kColours[static_cast<int>(which)]; }
QString ColourKey(DxColour which) { return QString("dxSpots/colour/") + Choice(which).key; }

// The chosen colours, read once for each drawing.
struct Palette {
    QColor newCountry = SavedDxColour(DxColour::NewCountry), newStation = SavedDxColour(DxColour::NewStation);
    QColor spot = SavedDxColour(DxColour::Spot), older = SavedDxColour(DxColour::Older), tuned = SavedDxColour(DxColour::Tuned);
};

DxHooks& Hooks() {
    static DxHooks hooks;
    return hooks;
}
std::function<void()>& Handler() {
    static std::function<void()> handler;
    return handler;
}

QColor Tone(const Palette& c, const DxEntry& e) { return e.newCountry ? c.newCountry : e.newStation ? c.newStation : QColor(); }
// Older spots are quieter.
QColor Ink(const Palette& c, const DxEntry& e) { return e.worked ? c.older.darker(130) : e.ageMinutes > 15 ? c.older : c.spot; }
QString Age(const DxEntry& e) { return QString("%1 min").arg(std::max(0, e.ageMinutes)); }
QString Mhz(double khz) { return QString::number(khz / 1000.0, 'f', 3); }

void Text(QPainter& p, const QRectF& r, int flags, const QString& text, const QColor& color, int px) {
    QFont f = p.font();
    f.setPixelSize(px);
    f.setBold(true);
    p.setFont(f);
    const QString shown = QFontMetrics(f).elidedText(text, Qt::ElideRight, static_cast<int>(r.width()));
    p.setPen(QColor(0, 0, 0, 190));
    p.drawText(r.translated(1, 1), flags, shown);
    p.setPen(color);
    p.drawText(r, flags, shown);
}

void Tint(QPainter& p, const QRectF& r, QColor c, int alpha) {
    if (!c.isValid()) return;
    c.setAlpha(alpha);
    p.fillRect(r, c);
    c.setAlpha(255);
    p.fillRect(QRectF(r.left(), r.top(), 3, r.height()), c);
}
} // namespace

DxLook SavedDxLook() { return static_cast<DxLook>(std::clamp(QSettings().value("dxSpots/look", 1).toInt(), 0, 3)); }
QColor SavedDxColour(DxColour which) {
    const QColor saved(QSettings().value(ColourKey(which)).toString());
    return saved.isValid() ? saved : Choice(which).builtIn;
}
bool DxColourChosen(DxColour which) { return QColor(QSettings().value(ColourKey(which)).toString()).isValid(); }
void SetDxColour(DxColour which, const QColor& colour) {
    if (colour.isValid()) QSettings().setValue(ColourKey(which), colour.name());
    else QSettings().remove(ColourKey(which));
}
void SetDxLookHandler(std::function<void()> handler) { Handler() = std::move(handler); }
void SetDxBoardHooks(DxHooks hooks) { Hooks() = std::move(hooks); }

void AddDxLookMenu(QMenu& menu, std::function<void()> changed, bool withSpeak) {
    if (withSpeak && Hooks().speaking && Hooks().toggleSpeaking) {
        QAction* speak = menu.addAction("Speak new spots");
        speak->setCheckable(true);
        speak->setChecked(Hooks().speaking());
        QObject::connect(speak, &QAction::triggered, speak, [] { Hooks().toggleSpeaking(); });
    }
    auto* colours = menu.addMenu("Spot colours");
    for (int i = 0; i < static_cast<int>(std::size(kColours)); ++i) {
        const auto which = static_cast<DxColour>(i);
        QPixmap swatch(14, 14);
        swatch.fill(SavedDxColour(which));
        QAction* action = colours->addAction(QIcon(swatch), QString::fromLatin1(kColours[i].name) + "...");
        QObject::connect(action, &QAction::triggered, action, [which, changed] {
            QColorDialog dialog(SavedDxColour(which));
            dialog.setWindowTitle(QString("Spot colour: ") + Choice(which).name);
            dialog.setWindowFlag(Qt::WindowStaysOnTopHint);   // a HUD stays on top, and must not cover it
            const auto after = changed;   // copies: the menu may be gone by the time the dialog closes
            const DxColour chosen = which;
            if (dialog.exec() != QDialog::Accepted) return;
            SetDxColour(chosen, dialog.selectedColor());
            if (after) after();
        });
    }
    colours->addSeparator();
    QObject::connect(colours->addAction("Built-in colours"), &QAction::triggered, colours, [changed] {
        for (int i = 0; i < static_cast<int>(std::size(kColours)); ++i) SetDxColour(static_cast<DxColour>(i), {});
        if (changed) changed();
    });
    auto* looks = menu.addMenu("Spot layout");
    looks->setToolTipsVisible(true);
    auto* group = new QActionGroup(looks);
    const char* names[] = {"Classic table", "Highlighted list", "Band map", "Cards"};
    const char* tips[] = {"The table as it was, with sorting by column.", "Newest first, needed ones coloured, older ones fading.",
                          "Spots placed by frequency, with a line where you are.", "Only the stations you have not worked on this band."};
    for (int i = 0; i < 4; ++i) {
        QAction* action = looks->addAction(QString::fromLatin1(names[i]));
        action->setToolTip("<qt>" + QString::fromLatin1(tips[i]) + "</qt>");
        action->setCheckable(true);
        action->setChecked(i == static_cast<int>(SavedDxLook()));
        group->addAction(action);
        QObject::connect(action, &QAction::triggered, looks, [i, changed] {
            QSettings().setValue("dxSpots/look", i);
            if (changed) changed();
            if (Handler()) Handler()();
        });
    }
}

std::vector<DxHit> PaintDxBoard(QPainter& p, const QSize& size, DxLook look, const DxData& data, int rx, int scrollRows) {
    std::vector<DxHit> hits;
    const double scale = size.width() / static_cast<double>(kDesignWidth);
    if (!(scale > 0.0)) return hits;
    const Palette c;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(scale, scale);
    const double height = size.height() / scale;
    double top = 0;
    if (rx > 0) {
        for (int i = 1; i <= 2; ++i) {
            const QRectF tab(2 + (i - 1) * 58, 1, 54, 19);
            p.setPen(QPen(QColor(255, 255, 255, 110), 1));
            p.setBrush(i == rx ? c.tuned : QColor(20, 30, 40, 150));
            p.drawRoundedRect(tab, 4, 4);
            Text(p, tab, Qt::AlignCenter, QString("RX%1").arg(i), c.spot, 12);
            hits.push_back({tab, i == 1 ? kDxHitRx1 : kDxHitRx2});
        }
        Text(p, QRectF(124, 1, 290, 19), Qt::AlignRight | Qt::AlignVCenter, data.band, c.older, 12);
        top = 24;
    }
    if (!data.filter.isEmpty()) {
        Text(p, QRectF(6, top, 408, 15), Qt::AlignLeft | Qt::AlignVCenter, "Logbook filter on: " + data.filter, c.newCountry, 11);
        top += 16;
    }
    const int count = static_cast<int>(data.spots.size());
    if (count == 0) {
        Text(p, QRectF(0, top, kDesignWidth, height - top), Qt::AlignCenter, "No spots on this band yet", c.older, 14);
    } else if (look == DxLook::BandMap) {
        double low = data.spots[0].freqKhz, high = low;
        for (const DxEntry& e : data.spots) {
            low = std::min(low, e.freqKhz);
            high = std::max(high, e.freqKhz);
        }
        if (data.tunedKhz > 0 && data.tunedKhz > low - 500 && data.tunedKhz < high + 500) {
            low = std::min(low, data.tunedKhz);
            high = std::max(high, data.tunedKhz);
        }
        const double pad = std::max(5.0, (high - low) * 0.05);
        low -= pad;
        high += pad;
        const double bottom = height - 8;
        const auto yOf = [&](double khz) { return bottom - (khz - low) / (high - low) * (bottom - top - 8); };
        for (int i = 0; i <= 4; ++i) {
            const double khz = low + (high - low) * i / 4.0;
            Text(p, QRectF(4, yOf(khz) - 7, 56, 14), Qt::AlignLeft | Qt::AlignVCenter, Mhz(khz), c.older, 11);
            p.fillRect(QRectF(60, yOf(khz), 8, 1), c.older);
        }
        p.fillRect(QRectF(68, top + 4, 1, bottom - top - 4), c.older);
        // Highest frequency first; names that would overlap go into the next column.
        std::vector<int> order(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i) order[static_cast<size_t>(i)] = i;
        std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
            return data.spots[static_cast<size_t>(a)].freqKhz > data.spots[static_cast<size_t>(b)].freqKhz;
        });
        double free[3] = {-1000, -1000, -1000};
        for (const int i : order) {
            const DxEntry& e = data.spots[static_cast<size_t>(i)];
            const double y = yOf(e.freqKhz) - 8;
            int column = 0;
            while (column < 3 && y < free[column]) ++column;
            if (column == 3) continue;   // too crowded to name: it is still in the list layouts
            free[column] = y + 16;
            const QRectF r(76 + column * 112, y, 108, 16);
            p.fillRect(QRectF(69, y + 8, 5, 1), c.older);
            Tint(p, r, Tone(c, e), 80);
            Text(p, r.adjusted(7, 0, -2, 0), Qt::AlignLeft | Qt::AlignVCenter, e.call, Ink(c, e), 12);
            hits.push_back({r, i});
        }
        if (data.tunedKhz >= low && data.tunedKhz <= high) {
            const double y = yOf(data.tunedKhz);
            p.fillRect(QRectF(60, y - 1, 354, 2), c.tuned);
            Text(p, QRectF(250, y - 16, 164, 14), Qt::AlignRight | Qt::AlignVCenter, "you " + Mhz(data.tunedKhz), c.tuned.lighter(160), 11);
        }
    } else if (look == DxLook::Cards) {
        constexpr double w = 138, h = 58;
        const int fits = std::max(1, static_cast<int>((height - top - 18) / h)) * 3;
        int shown = 0, worked = 0;
        for (int i = 0; i < count; ++i) {
            const DxEntry& e = data.spots[static_cast<size_t>(i)];
            if (e.worked) {
                ++worked;
                continue;
            }
            if (shown >= fits) continue;
            const QRectF card(2 + (shown % 3) * (w + 1), top + 2 + (shown / 3) * h, w - 3, h - 4);
            QColor fill = Tone(c, e);
            if (fill.isValid()) fill.setAlpha(e.ageMinutes > 15 ? 45 : 90);
            p.setPen(QPen(QColor(255, 255, 255, 70), 1));
            p.setBrush(fill.isValid() ? fill : QColor(20, 30, 40, 150));
            p.drawRoundedRect(card, 5, 5);
            Text(p, card.adjusted(6, 2, -4, -34), Qt::AlignLeft | Qt::AlignVCenter, e.call, Ink(c, e), 14);
            Text(p, card.adjusted(6, 19, -4, -17), Qt::AlignLeft | Qt::AlignVCenter, Mhz(e.freqKhz) + "  " + e.mode, Ink(c, e), 11);
            Text(p, card.adjusted(6, 35, -4, -1), Qt::AlignLeft | Qt::AlignVCenter, Age(e) + "  " + e.country, c.older, 11);
            hits.push_back({card, i});
            ++shown;
        }
        if (worked > 0) Text(p, QRectF(6, height - 17, 400, 15), Qt::AlignLeft | Qt::AlignVCenter, QString("Worked stations hidden: %1").arg(worked), c.older, 11);
    } else {
        constexpr double h = 20;
        const int fits = std::max(1, static_cast<int>((height - top) / h));
        const int first = std::clamp(scrollRows, 0, std::max(0, count - fits));
        double y = top;
        for (int i = first; i < count && i < first + fits; ++i, y += h) {
            const DxEntry& e = data.spots[static_cast<size_t>(i)];
            const QRectF r(2, y, kDesignWidth - 4, h - 1);
            Tint(p, r, Tone(c, e), e.ageMinutes > 15 ? 40 : e.ageMinutes > 5 ? 65 : 90);
            Text(p, QRectF(8, y, 62, h), Qt::AlignLeft | Qt::AlignVCenter, Mhz(e.freqKhz), Ink(c, e), 12);
            Text(p, QRectF(74, y, 92, h), Qt::AlignLeft | Qt::AlignVCenter, e.call, Ink(c, e), 13);
            Text(p, QRectF(170, y, 40, h), Qt::AlignLeft | Qt::AlignVCenter, e.mode, c.older, 11);
            Text(p, QRectF(212, y, 148, h), Qt::AlignLeft | Qt::AlignVCenter, e.country, Ink(c, e), 12);
            Text(p, QRectF(360, y, 54, h), Qt::AlignRight | Qt::AlignVCenter, Age(e), c.older, 11);
            hits.push_back({r, i});
        }
    }
    p.restore();
    return hits;
}

DxBoard::DxBoard(int rx, QWidget* parent) : QWidget(parent), _fixedRx(rx) {
    setAttribute(Qt::WA_TranslucentBackground);
    setMinimumHeight(60);
    setToolTip(QString("<qt>DX spots for this receiver's band. Amber: a country not in your logbook on this band. Green: a new station. %1 a spot to tune "
                       "to it. Right-click for another layout, or your own colours.</qt>").arg(rx == 0 ? "Click" : "Double-click"));
    auto* timer = new QTimer(this);
    timer->setInterval(1000);
    QObject::connect(timer, &QTimer::timeout, this, [this] {
        if (isVisible()) Fetch();
    });
    timer->start();
}

int DxBoard::Receiver() const {
    return _fixedRx > 0 ? _fixedRx : QSettings().value("hud/dxSpotsRx", 1).toInt() == 2 ? 2 : 1;
}

// Read outside painting: the first read may have to start the spot feed.
void DxBoard::Fetch() {
    if (Hooks().data) _data = Hooks().data(Receiver());
    update();
}

void DxBoard::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    QTimer::singleShot(0, this, [this] { Fetch(); });
}

void DxBoard::paintEvent(QPaintEvent*) {
    QPainter p(this);
    _hits = PaintDxBoard(p, size(), SavedDxLook(), _data, _fixedRx > 0 ? 0 : Receiver(), _scrollRows);
}

const DxHit* DxBoard::HitAt(const QPointF& position) const {
    const double scale = width() / static_cast<double>(kDesignWidth);
    if (!(scale > 0.0)) return nullptr;
    for (const DxHit& hit : _hits)
        if (hit.rect.contains(position / scale)) return &hit;
    return nullptr;
}

void DxBoard::Tune(int spot) {
    if (spot < 0 || spot >= static_cast<int>(_data.spots.size()) || !Hooks().tune) return;
    const DxEntry chosen = _data.spots[static_cast<size_t>(spot)];
    Hooks().tune(Receiver(), chosen);
}

void DxBoard::mousePressEvent(QMouseEvent* event) {
    const DxHit* hit = event->button() == Qt::LeftButton ? HitAt(event->position()) : nullptr;
    _pressed = hit ? hit->spot : -100;
    if (!hit) event->ignore();   // lets a HUD be dragged by the empty parts
}

void DxBoard::mouseReleaseEvent(QMouseEvent* event) {
    const int pressed = _pressed;
    _pressed = -100;
    const DxHit* hit = HitAt(event->position());
    if (pressed == -100 || !hit || hit->spot != pressed) {
        event->ignore();
        return;
    }
    if (pressed == kDxHitRx1 || pressed == kDxHitRx2) {
        QSettings().setValue("hud/dxSpotsRx", pressed == kDxHitRx1 ? 1 : 2);
        _scrollRows = 0;
        Fetch();
    } else if (_fixedRx == 0) {
        Tune(pressed);
    }
}

void DxBoard::mouseDoubleClickEvent(QMouseEvent* event) {
    const DxHit* hit = HitAt(event->position());
    if (!hit) {
        event->ignore();
        return;
    }
    if (_fixedRx > 0) Tune(hit->spot);
}

void DxBoard::wheelEvent(QWheelEvent* event) {
    if (SavedDxLook() != DxLook::Highlighted) {
        event->ignore();
        return;
    }
    _scrollRows = std::clamp(_scrollRows + (event->angleDelta().y() > 0 ? -3 : 3), 0, std::max(0, static_cast<int>(_data.spots.size()) - 1));
    update();
}

} // namespace hl2::gui
