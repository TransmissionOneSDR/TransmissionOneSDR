#include "decode_board.hpp"

#include "theme.hpp"

#include <algorithm>

#include <QAction>
#include <QActionGroup>
#include <QMenu>
#include <QPainter>
#include <QSet>
#include <QSettings>
#include <QStringList>
#include <QTimer>
#include <QWheelEvent>

namespace hl2::gui {

namespace {
constexpr int kDesignWidth = 420;
const QColor kText(235, 244, 255), kDim(160, 178, 194), kRed(235, 90, 70), kAmber(255, 190, 70), kGreen(40, 190, 135);

std::function<std::vector<DecodeEntry>()>& Source() {
    static std::function<std::vector<DecodeEntry>()> source;
    return source;
}
std::function<void()>& Handler() {
    static std::function<void()> handler;
    return handler;
}

int Rank(const DecodeEntry& e) { return e.toMe ? 0 : e.cq && e.newCountry ? 1 : e.cq && !e.worked ? 2 : e.cq ? 3 : 4; }
QColor Tone(const DecodeEntry& e) { return e.toMe ? kRed : e.newCountry ? kAmber : e.cq ? kGreen : QColor(); }
QString Note(const DecodeEntry& e) {
    if (e.toMe) return "calling you";
    if (e.newCountry) return "new: " + e.country;
    if (e.worked) return "worked";
    return e.country;
}

// As the Digital Decodes table writes it, in MHz; nothing when the dial was unreadable.
QString Frequency(const DecodeEntry& e) { return e.freqHz > 0.0 ? QString::number(e.freqHz / 1'000'000.0, 'f', 6) : QString(); }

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

// The fill of a group box in the chosen interface style.
QColor PanelColour() {
    const QString style = CurrentInterfaceStyle();
    return QColor(style == "soft" ? "#1b1f28" : style == "rack" ? "#2d3032" : style == "outline" ? "#080d14" : "#15171b");
}
QColor Blend(const QColor& from, const QColor& to, double part) {
    const auto mix = [part](int a, int b) { return static_cast<int>(a + (b - a) * part); };
    return {mix(from.red(), to.red()), mix(from.green(), to.green()), mix(from.blue(), to.blue())};
}

// A tinted strip behind a row that matters.
void Tint(QPainter& p, const QRectF& r, QColor c) {
    if (!c.isValid()) return;
    c.setAlpha(80);
    p.fillRect(r, c);
    c.setAlpha(255);
    p.fillRect(QRectF(r.left(), r.top(), 3, r.height()), c);
}
} // namespace

void ClassifyDecode(const QString& message, const QString& myCall, bool& cq, bool& toMe) {
    const QStringList words = message.toUpper().split(' ', Qt::SkipEmptyParts);
    cq = words.contains("CQ");
    QString first = words.value(0);
    first.remove('<').remove('>');
    toMe = !myCall.trimmed().isEmpty() && first == myCall.trimmed().toUpper();
}

std::vector<DecodeEntry> RecentStations(const std::vector<DecodeEntry>& entries) {
    std::vector<DecodeEntry> out;
    if (entries.empty()) return out;
    qint64 newest = 0;
    for (const DecodeEntry& e : entries) newest = std::max(newest, e.epochSeconds);
    QSet<QString> seen;
    for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
        if (it->call.isEmpty() || it->epochSeconds < newest - 120 || seen.contains(it->call)) continue;
        seen.insert(it->call);
        out.push_back(*it);
    }
    std::stable_sort(out.begin(), out.end(), [](const DecodeEntry& a, const DecodeEntry& b) {
        return Rank(a) != Rank(b) ? Rank(a) < Rank(b) : a.snrDb > b.snrDb;
    });
    return out;
}

DecodeLook SavedDecodeLook() { return static_cast<DecodeLook>(std::clamp(QSettings().value("digitalDecodes/look", 1).toInt(), 0, 3)); }

void SetDecodeLookHandler(std::function<void()> handler) { Handler() = std::move(handler); }
void SetDecodeBoardSource(std::function<std::vector<DecodeEntry>()> source) { Source() = std::move(source); }

void AddDecodeLookMenu(QMenu& menu, std::function<void()> changed) {
    auto* looks = menu.addMenu("Decode layout");
    looks->setToolTipsVisible(true);
    auto* group = new QActionGroup(looks);
    const char* names[] = {"Classic table", "Highlighted list", "Most important first", "One card per station"};
    const char* tips[] = {"The table as it was, with sorting by column.", "Every message, with calls to you, new countries and CQs coloured.",
                          "Calls to you, then stations calling CQ, newest countries first.", "A card for each station heard in the last two minutes."};
    for (int i = 0; i < 4; ++i) {
        QAction* action = looks->addAction(QString::fromLatin1(names[i]));
        action->setToolTip("<qt>" + QString::fromLatin1(tips[i]) + "</qt>");
        action->setCheckable(true);
        action->setChecked(i == static_cast<int>(SavedDecodeLook()));
        group->addAction(action);
        QObject::connect(action, &QAction::triggered, looks, [i, changed] {
            QSettings().setValue("digitalDecodes/look", i);
            if (changed) changed();
            if (Handler()) Handler()();
        });
    }
}

void PaintDecodeBoard(QPainter& p, const QSize& size, DecodeLook look, const std::vector<DecodeEntry>& entries, int scrollRows) {
    const double scale = size.width() / static_cast<double>(kDesignWidth);
    if (!(scale > 0.0)) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(scale, scale);
    const double height = size.height() / scale;
    if (entries.empty()) {
        Text(p, QRectF(0, 0, kDesignWidth, height), Qt::AlignCenter, "Nothing decoded yet", kDim, 14);
        p.restore();
        return;
    }
    if (look == DecodeLook::Important) {
        const std::vector<DecodeEntry> stations = RecentStations(entries);
        double y = 2;
        int others = 0;
        const auto section = [&](const char* title, bool wantToMe) {
            bool headed = false;
            for (const DecodeEntry& e : stations) {
                if (wantToMe ? !e.toMe : (e.toMe || !e.cq)) continue;
                if (y + (headed ? 22 : 40) > height - 22) return;
                if (!headed) {
                    Text(p, QRectF(6, y, 400, 16), Qt::AlignLeft | Qt::AlignVCenter, title, kDim, 12);
                    y += 18;
                    headed = true;
                }
                const QRectF row(2, y, kDesignWidth - 4, 21);
                Tint(p, row, Tone(e));
                Text(p, QRectF(10, y, 34, 21), Qt::AlignRight | Qt::AlignVCenter, QString::number(e.snrDb), kDim, 13);
                Text(p, QRectF(50, y, 96, 21), Qt::AlignLeft | Qt::AlignVCenter, e.call, kText, 14);
                Text(p, QRectF(148, y, 68, 21), Qt::AlignRight | Qt::AlignVCenter, Frequency(e), kDim, 12);
                Text(p, QRectF(224, y, 190, 21), Qt::AlignLeft | Qt::AlignVCenter, e.toMe ? e.message : Note(e), kText, 13);
                y += 22;
            }
        };
        section("Calling you", true);
        section("Calling CQ", false);
        for (const DecodeEntry& e : stations)
            if (!e.toMe && !e.cq) ++others;
        Text(p, QRectF(6, std::min(y + 2, height - 18), 400, 16), Qt::AlignLeft | Qt::AlignVCenter, QString("Other stations: %1").arg(others), kDim, 12);
    } else if (look == DecodeLook::Cards) {
        const std::vector<DecodeEntry> stations = RecentStations(entries);
        constexpr double w = 138, h = 58;
        const QColor panel = PanelColour();
        const int fits = std::max(1, static_cast<int>(height / h)) * 3;
        for (int i = 0; i < static_cast<int>(stations.size()) && i < fits; ++i) {
            const DecodeEntry& e = stations[static_cast<size_t>(i)];
            const QRectF card(2 + (i % 3) * (w + 1), 2 + (i / 3) * h, w - 3, h - 4);
            // The app's own panel and accent colours. Calling you is the red of PTT; a new country is filled with the accent, a CQ outlined in it.
            const QColor accent = AccentColor();
            QColor fill = panel, edge("#24262b");
            if (e.toMe) {
                fill = QColor("#6e2a23");
                edge = QColor("#ff6b57");
            } else if (e.newCountry) {
                fill = Blend(panel, accent, 0.38);
                edge = accent;
            } else if (e.cq) {
                fill = Blend(panel, accent, 0.12);
                edge = accent;
            }
            fill.setAlpha(235);
            p.setPen(QPen(edge, 1));
            p.setBrush(fill);
            p.drawRoundedRect(card, 7, 7);
            Text(p, card.adjusted(6, 2, -4, -34), Qt::AlignLeft | Qt::AlignVCenter, e.call, e.toMe ? kText : AccentLightColor(), 14);
            Text(p, card.adjusted(6, 19, -4, -17), Qt::AlignLeft | Qt::AlignVCenter, e.toMe ? "calling you" : !e.cq ? Note(e) : Note(e).isEmpty() ? "CQ" : "CQ, " + Note(e), kText, 11);
            Text(p, card.adjusted(6, 35, -4, -1), Qt::AlignLeft | Qt::AlignVCenter, Frequency(e), kText, 11);
            Text(p, card.adjusted(68, 35, -5, -1), Qt::AlignRight | Qt::AlignVCenter, QString("%1 dB %2").arg(e.snrDb).arg(e.mode), kDim, 10);
        }
    } else {
        constexpr double h = 20;
        const int count = static_cast<int>(entries.size());
        const int fits = std::max(1, static_cast<int>(height / h));
        const int last = count - std::clamp(scrollRows, 0, std::max(0, count - fits));   // one past the lowest row shown
        double y = 0;
        for (int i = std::max(0, last - fits); i < last; ++i, y += h) {
            const DecodeEntry& e = entries[static_cast<size_t>(i)];
            const QColor tone = Tone(e);
            Tint(p, QRectF(2, y, kDesignWidth - 4, h - 1), tone);
            const QColor ink = tone.isValid() ? kText : kDim;
            Text(p, QRectF(8, y, 56, h), Qt::AlignLeft | Qt::AlignVCenter, e.time, kDim, 11);
            Text(p, QRectF(66, y, 26, h), Qt::AlignRight | Qt::AlignVCenter, QString::number(e.snrDb), kDim, 12);
            Text(p, QRectF(98, y, 66, h), Qt::AlignRight | Qt::AlignVCenter, Frequency(e), ink, 11);
            Text(p, QRectF(172, y, 154, h), Qt::AlignLeft | Qt::AlignVCenter, e.message, ink, 13);
            Text(p, QRectF(330, y, 84, h), Qt::AlignRight | Qt::AlignVCenter, Note(e), ink, 11);
        }
    }
    p.restore();
}

DecodeBoard::DecodeBoard(QWidget* parent) : QWidget(parent) {
    setAttribute(Qt::WA_TranslucentBackground);
    setMinimumHeight(60);
    setToolTip("<qt>Digital decodes. Red: calling you. Amber: a country not in your logbook on this band. Green: calling CQ. The cards use your accent colour instead of amber and green: filled for a new country, outlined for a CQ. Right-click for another layout.</qt>");
    auto* timer = new QTimer(this);
    timer->setInterval(500);
    QObject::connect(timer, &QTimer::timeout, this, [this] {
        if (isVisible()) Fetch();
    });
    timer->start();
}

// Read outside painting: the first read may have to open the logbook.
void DecodeBoard::Fetch() {
    if (Source()) _entries = Source()();
    update();
}

void DecodeBoard::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    QTimer::singleShot(0, this, [this] { Fetch(); });
}

void DecodeBoard::paintEvent(QPaintEvent*) {
    QPainter p(this);
    PaintDecodeBoard(p, size(), SavedDecodeLook(), _entries, _scrollRows);
}

void DecodeBoard::wheelEvent(QWheelEvent* event) {
    if (SavedDecodeLook() != DecodeLook::Highlighted) {
        event->ignore();
        return;
    }
    _scrollRows = std::clamp(_scrollRows + (event->angleDelta().y() > 0 ? 3 : -3), 0, 1000);
    update();
}

} // namespace hl2::gui
