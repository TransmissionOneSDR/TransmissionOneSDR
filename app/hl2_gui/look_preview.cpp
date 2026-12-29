#include "look_preview.hpp"

#include <QAction>
#include <QGuiApplication>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <algorithm>
#include <cmath>

namespace hl2::gui {

namespace {
const QColor kBack(14, 15, 19), kPanel(30, 31, 38), kLine(70, 72, 84), kText(200, 204, 212), kDim(110, 114, 126), kGreen(46, 204, 113),
    kAmber(241, 196, 15), kOrange(230, 126, 34), kRed(231, 76, 60), kBlue(66, 153, 225);

void Rows(QPainter& p, QRectF area, int rows, bool zebra, bool lines, bool accent) {
    const double h = area.height() / rows;
    for (int i = 0; i < rows; ++i) {
        const QRectF r(area.left(), area.top() + i * h, area.width(), h);
        if (zebra && i % 2 == 1) p.fillRect(r, kPanel);
        if (accent && i == 1) p.fillRect(QRectF(r.left(), r.top(), 3, r.height()), kGreen);
        if (lines) {
            p.setPen(kLine);
            p.drawLine(r.bottomLeft(), r.bottomRight());
        }
        p.setPen(Qt::NoPen);
        p.setBrush(i == 0 && lines ? kText : kDim);
        double x = r.left() + 6;
        for (double w : {30.0, 54.0, 24.0, 40.0}) {
            if (x + w > r.right() - 4) break;
            p.drawRoundedRect(QRectF(x, r.center().y() - 2, w, 4), 2, 2);
            x += w + 10;
        }
    }
}

void World(QPainter& p, QRectF a) {
    p.setPen(kLine);
    p.setBrush(kPanel);
    p.drawRoundedRect(a, 4, 4);
    p.setPen(QPen(kDim, 1));
    p.setBrush(QColor(52, 60, 74));
    for (QRectF c : {QRectF(0.10, 0.22, 0.22, 0.34), QRectF(0.38, 0.18, 0.16, 0.26), QRectF(0.44, 0.46, 0.14, 0.32), QRectF(0.62, 0.20, 0.26, 0.30)})
        p.drawEllipse(QRectF(a.left() + c.x() * a.width(), a.top() + c.y() * a.height(), c.width() * a.width(), c.height() * a.height()));
}

void Dot(QPainter& p, QPointF at, double r, QColor c) {
    p.setPen(Qt::NoPen);
    p.setBrush(c);
    p.drawEllipse(at, r, r);
}

void Draw(QPainter& p, LookSketch look, QRectF a) {
    switch (look) {
    case LookSketch::TableClassic: Rows(p, a, 7, false, true, false); break;
    case LookSketch::TableList: Rows(p, a, 7, true, false, true); break;
    case LookSketch::TableCards: {
        const double w = (a.width() - 8) / 2, h = (a.height() - 12) / 3;
        for (int i = 0; i < 6; ++i) {
            const QRectF r(a.left() + (i % 2) * (w + 8), a.top() + (i / 2) * (h + 6), w, h);
            p.setPen(kLine);
            p.setBrush(kPanel);
            p.drawRoundedRect(r, 5, 5);
            p.setPen(Qt::NoPen);
            p.setBrush(kText);
            p.drawRoundedRect(QRectF(r.left() + 6, r.top() + 6, w * 0.5, 5), 2, 2);
            p.setBrush(kDim);
            p.drawRoundedRect(QRectF(r.left() + 6, r.top() + 16, w * 0.75, 4), 2, 2);
        }
        break;
    }
    case LookSketch::MapWorld: {
        World(p, a);
        for (QPointF d : {QPointF(0.3, 0.4), QPointF(0.5, 0.35), QPointF(0.72, 0.4)}) Dot(p, {a.left() + d.x() * a.width(), a.top() + d.y() * a.height()}, 3, kGreen);
        break;
    }
    case LookSketch::MapRings: {
        p.fillRect(a, kBack);
        const QPointF c = a.center();
        for (int i = 1; i <= 4; ++i) {
            p.setPen(QPen(i == 4 ? kLine : kPanel.lighter(150), 1));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(c, i * a.height() * 0.11, i * a.height() * 0.11);
        }
        Dot(p, c, 3.5, kAmber);
        for (int i = 0; i < 6; ++i) Dot(p, c + QPointF(std::cos(i * 1.1) * a.height() * (0.12 + 0.07 * i), std::sin(i * 1.1) * a.height() * (0.12 + 0.07 * i)), 2.5, kGreen);
        break;
    }
    case LookSketch::MapBoard: {
        const double w = a.width() / 5, h = a.height() / 6;
        for (int r = 0; r < 6; ++r)
            for (int c = 0; c < 5; ++c) {
                p.setPen(Qt::NoPen);
                p.setBrush((r * 3 + c * 2) % 5 < 2 ? kGreen : kPanel);
                p.drawRoundedRect(QRectF(a.left() + c * w + 2, a.top() + r * h + 2, w - 4, h - 4), 3, 3);
            }
        break;
    }
    case LookSketch::MapSpotsByBand: {
        World(p, a);
        const QColor cols[] = {kRed, kOrange, kAmber, kGreen, kBlue};
        for (int i = 0; i < 14; ++i)
            Dot(p, {a.left() + a.width() * (0.12 + 0.75 * std::fmod(i * 0.37, 1.0)), a.top() + a.height() * (0.2 + 0.6 * std::fmod(i * 0.61, 1.0))}, 2.8, cols[i % 5]);
        break;
    }
    case LookSketch::ChartLine: {
        p.setPen(kLine);
        for (int i = 1; i < 4; ++i) p.drawLine(QPointF(a.left(), a.top() + i * a.height() / 4), QPointF(a.right(), a.top() + i * a.height() / 4));
        QPainterPath path;
        for (int i = 0; i <= 40; ++i) {
            const double t = i / 40.0, y = 1.0 - 0.8 * std::exp(-std::pow((t - 0.45) / 0.18, 2.0));
            const QPointF pt(a.left() + t * a.width(), a.top() + 6 + y * (a.height() - 12));
            i == 0 ? path.moveTo(pt) : path.lineTo(pt);
        }
        p.setPen(QPen(kGreen, 2));
        p.setBrush(Qt::NoBrush);
        p.drawPath(path);
        break;
    }
    case LookSketch::ChartStrip: {
        const QRectF strip(a.left(), a.center().y() - a.height() * 0.2, a.width(), a.height() * 0.4);
        for (int i = 0; i < 40; ++i) {
            const double t = i / 39.0, d = std::abs(t - 0.45);
            p.fillRect(QRectF(strip.left() + i * strip.width() / 40, strip.top(), strip.width() / 40 + 1, strip.height()),
                       d < 0.1 ? kGreen : d < 0.2 ? kAmber : d < 0.3 ? kOrange : kRed);
        }
        p.setPen(kText);
        QFont f = p.font();
        f.setBold(true);
        f.setPixelSize(int(a.height() * 0.2));
        p.setFont(f);
        p.drawText(QRectF(a.left(), a.top(), a.width(), strip.top() - a.top()), Qt::AlignCenter, "1.2");
        break;
    }
    case LookSketch::ChartBars: {
        const int n = 14;
        const double w = a.width() / n;
        for (int i = 0; i < n; ++i) {
            const double v = 0.15 + 0.85 * std::min(1.0, std::pow((i / double(n - 1) - 0.45) / 0.4, 2.0) + 0.05);
            p.setPen(Qt::NoPen);
            p.setBrush(v < 0.35 ? kGreen : v < 0.6 ? kAmber : v < 0.85 ? kOrange : kRed);
            p.drawRect(QRectF(a.left() + i * w + 2, a.bottom() - v * a.height(), w - 4, v * a.height()));
        }
        break;
    }
    case LookSketch::PortButtons: {
        for (int i = 0; i < 4; ++i) {
            const QRectF r(a.left() + 8, a.top() + 4 + i * (a.height() - 8) / 4, a.width() - 16, (a.height() - 8) / 4 - 5);
            p.setPen(kLine);
            p.setBrush(i == 1 ? kBlue.darker(130) : kPanel);
            p.drawRoundedRect(r, 3, 3);
        }
        break;
    }
    case LookSketch::PortTiles: {
        for (int i = 0; i < 4; ++i) {
            const QRectF r(a.left() + 4 + (i % 2) * (a.width() / 2), a.top() + 4 + (i / 2) * (a.height() / 2), a.width() / 2 - 8, a.height() / 2 - 8);
            p.setPen(i == 1 ? QPen(kGreen, 2) : QPen(kLine, 1));
            p.setBrush(kPanel);
            p.drawRoundedRect(r, 8, 8);
            p.setPen(Qt::NoPen);
            p.setBrush(i == 1 ? kGreen : kDim);
            p.drawEllipse(QPointF(r.left() + 14, r.center().y()), 4, 4);
        }
        break;
    }
    case LookSketch::PortLadder: {
        const double x = a.left() + a.width() * 0.3;
        p.setPen(QPen(kLine, 2));
        p.drawLine(QPointF(x, a.top() + 6), QPointF(x, a.bottom() - 6));
        for (int i = 0; i < 4; ++i) {
            const double y = a.top() + 14 + i * (a.height() - 28) / 3;
            Dot(p, {x, y}, 6, i == 1 ? kGreen : kPanel);
            p.setPen(Qt::NoPen);
            p.setBrush(i == 1 ? kText : kDim);
            p.drawRoundedRect(QRectF(x + 16, y - 3, a.width() * 0.4, 6), 3, 3);
        }
        break;
    }
    case LookSketch::MetersClassic: {
        for (int i = 0; i < 3; ++i) {
            const QRectF r(a.left() + 8, a.top() + 10 + i * a.height() / 3.2, a.width() - 16, 12);
            p.setPen(Qt::NoPen);
            p.setBrush(kPanel);
            p.drawRoundedRect(r, 3, 3);
            p.setBrush(i == 2 ? kAmber : kGreen);
            p.drawRoundedRect(QRectF(r.left(), r.top(), r.width() * (0.8 - i * 0.2), r.height()), 3, 3);
        }
        break;
    }
    case LookSketch::MetersGauges: {
        for (int i = 0; i < 2; ++i) {
            const QRectF r(a.left() + 8 + i * (a.width() / 2), a.top() + 10, a.width() / 2 - 16, a.width() / 2 - 16);
            p.setPen(QPen(kPanel.lighter(160), 6, Qt::SolidLine, Qt::RoundCap));
            p.drawArc(r, 200 * 16, -220 * 16);
            p.setPen(QPen(i ? kAmber : kGreen, 6, Qt::SolidLine, Qt::RoundCap));
            p.drawArc(r, 200 * 16, -(i ? 150 : 90) * 16);
        }
        break;
    }
    case LookSketch::ReadoutBig: {
        p.setPen(kGreen);
        QFont f = p.font();
        f.setBold(true);
        f.setPixelSize(int(a.height() * 0.5));
        p.setFont(f);
        p.drawText(a, Qt::AlignCenter, "1.3");
        break;
    }
    case LookSketch::CardsClassic: {
        for (int i = 0; i < 4; ++i) {
            const QRectF r(a.left() + 4 + (i % 2) * (a.width() / 2), a.top() + 4 + (i / 2) * (a.height() / 2), a.width() / 2 - 8, a.height() / 2 - 8);
            p.setPen(kLine);
            p.setBrush(kPanel);
            p.drawRect(r);
            p.setPen(Qt::NoPen);
            p.setBrush(kText);
            p.drawRoundedRect(QRectF(r.left() + 6, r.top() + 6, r.width() * 0.4, 4), 2, 2);
        }
        break;
    }
    case LookSketch::Scoreboard: {
        p.setPen(Qt::NoPen);
        for (int i = 0; i < 3; ++i) {
            const QRectF r(a.left() + 6, a.top() + 6 + i * a.height() / 3, a.width() - 12, a.height() / 3 - 6);
            p.setBrush(kPanel);
            p.drawRoundedRect(r, 4, 4);
            QFont f = p.font();
            f.setBold(true);
            f.setPixelSize(int(r.height() * 0.7));
            p.setFont(f);
            p.setPen(i == 0 ? kAmber : kGreen);
            p.drawText(r.adjusted(0, 0, -8, 0), Qt::AlignRight | Qt::AlignVCenter, QString::number(88 - i * 31));
            p.setPen(Qt::NoPen);
            p.setBrush(kDim);
            p.drawRoundedRect(QRectF(r.left() + 8, r.center().y() - 2, r.width() * 0.3, 4), 2, 2);
        }
        break;
    }
    case LookSketch::SliceForm: {
        for (int i = 0; i < 5; ++i) {
            const double y = a.top() + 6 + i * a.height() / 5;
            p.setPen(kLine);
            p.setBrush(kPanel);
            p.drawRect(QRectF(a.left() + 6, y, a.width() * 0.35, 12));
            p.drawRect(QRectF(a.left() + 14 + a.width() * 0.35, y, a.width() * 0.45, 12));
        }
        break;
    }
    case LookSketch::SliceCards: Draw(p, LookSketch::TableCards, a); break;
    case LookSketch::SliceBandStrip: {
        p.fillRect(QRectF(a.left(), a.center().y() - 3, a.width(), 6), kPanel);
        for (int i = 0; i < 3; ++i) {
            const double x = a.left() + a.width() * (0.2 + 0.28 * i);
            p.setPen(QPen(i == 0 ? kGreen : kBlue, 2));
            p.drawLine(QPointF(x, a.top() + 12), QPointF(x, a.bottom() - 12));
            p.setPen(Qt::NoPen);
            p.setBrush(i == 0 ? kGreen : kBlue);
            p.drawRoundedRect(QRectF(x - 14, a.top() + 6 + (i % 2) * (a.height() - 26), 28, 12), 3, 3);
        }
        break;
    }
    case LookSketch::SliceCompact: Rows(p, a, 8, true, false, false); break;
    }
}

LookSketch Fallback(const QString&) { return LookSketch::TableClassic; }
} // namespace

QPixmap DrawLookSketch(LookSketch look, QSize size, double pixelRatio) {
    QPixmap pm(size * pixelRatio);
    pm.setDevicePixelRatio(pixelRatio);
    pm.fill(kBack);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    QFont f = p.font();
    f.setPixelSize(12);
    p.setFont(f);
    Draw(p, look, QRectF(QPointF(10, 10), QSizeF(size.width() - 20, size.height() - 20)));
    p.setPen(QPen(kLine, 1));
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(0.5, 0.5, size.width() - 1, size.height() - 1));
    return pm;
}

std::vector<LookSketch> SketchesForNames(const QStringList& names) {
    struct Entry { const char* name; LookSketch sketch; };
    static const Entry table[] = {
        {"Classic buttons", LookSketch::PortButtons}, {"Port tiles", LookSketch::PortTiles}, {"Ladder", LookSketch::PortLadder},
        {"Classic meters", LookSketch::MetersClassic}, {"Gauges", LookSketch::MetersGauges}, {"Big readout", LookSketch::ReadoutBig},
        {"Classic cards", LookSketch::CardsClassic}, {"Scoreboard", LookSketch::Scoreboard},
    };
    std::vector<LookSketch> out;
    for (const QString& n : names) {
        LookSketch s = Fallback(n);
        for (const Entry& e : table) if (n == QLatin1String(e.name)) s = e.sketch;
        out.push_back(s);
    }
    return out;
}

void AttachLookPreviews(QMenu* menu, std::vector<LookSketch> sketches) {
    if (!menu || sketches.empty()) return;
    auto* label = new QLabel(menu);
    label->setWindowFlags(Qt::ToolTip | Qt::FramelessWindowHint);
    label->setAttribute(Qt::WA_ShowWithoutActivating);
    label->setAttribute(Qt::WA_TransparentForMouseEvents);
    const QSize size(220, 132);
    label->setFixedSize(size);
    const auto actions = menu->actions();
    for (int i = 0; i < static_cast<int>(actions.size()) && i < static_cast<int>(sketches.size()); ++i) {
        const LookSketch sketch = sketches[i];
        QObject::connect(actions[i], &QAction::hovered, label, [menu, label, sketch, size] {
            const double ratio = menu->devicePixelRatioF();
            label->setPixmap(DrawLookSketch(sketch, size, ratio));
            QRect g = menu->geometry();
            QPoint at(g.right() + 6, g.top());
            if (const QScreen* s = QGuiApplication::screenAt(g.center())) {
                const QRect sg = s->availableGeometry();
                if (at.x() + size.width() > sg.right()) at.setX(g.left() - size.width() - 6);
                at.setY(std::clamp(at.y(), sg.top(), sg.bottom() - size.height()));
            }
            label->move(at);
            label->show();
        });
    }
    QObject::connect(menu, &QMenu::aboutToHide, label, &QLabel::hide);
}

} // namespace hl2::gui
