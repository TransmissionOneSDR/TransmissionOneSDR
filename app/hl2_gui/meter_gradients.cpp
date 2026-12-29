#include "meter_gradients.hpp"
#include "custom_gradient.hpp"
#include "meter_widget.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QMenu>
#include <QPainter>
#include <QSettings>
#include <QWidget>

namespace hl2::gui {

namespace {

struct ValueStop { double at; QRgb colour; };

constexpr QRgb kSlate = 0xff6482a0, kBlue = 0xff378add, kCyan = 0xff3cc8dc, kTeal = 0xff28b4aa, kGreen = 0xff28be87, kAmber = 0xffffbe46,
               kRed = 0xffeb5a46, kViolet = 0xff966ee6;

// Neon and Tron colours (2026-12-16): each replaces the everyday colours one for one, so the changes stay at the same readings.
struct Glow { const char* id; const char* name; const char* tip; QRgb slate, blue, cyan, teal, green, amber, red, violet; };
constexpr Glow kGlows[] = {
    {"neon", "Neon", "Bright neon green, yellow and red.",
     0xff00a8ff, 0xff2f6bff, 0xff00f0ff, 0xff00ffc8, 0xff39ff14, 0xfffff01f, 0xffff1744, 0xffbf00ff},
    {"neon-pink", "Neon pink and blue", "Neon blue and cyan, then purple and hot pink at the top end.",
     0xff3d5cff, 0xff4d4dff, 0xff00b7ff, 0xff00e5ff, 0xff00f0ff, 0xffc44dff, 0xffff10a0, 0xffff4dd2},
    {"neon-lime", "Neon lime and orange", "Neon lime, then orange and pink at the top end.",
     0xff00d68f, 0xff00ffa3, 0xff5cff5c, 0xff9dff00, 0xffc6ff00, 0xffff8c00, 0xffff1493, 0xffff6ec7},
    {"tron", "Tron", "Electric cyan running to white, then orange and red at the top end, with a glow and grid in the style of Tron.",
     0xff0a7ea4, 0xff1478ff, 0xff00c8ff, 0xff18e7ff, 0xffb8fbff, 0xffff9f1c, 0xffff2a1a, 0xffffffff},
};

QRgb Recolour(QRgb colour, const Glow& g) {
    switch (colour) {
        case kSlate: return g.slate;
        case kBlue: return g.blue;
        case kCyan: return g.cyan;
        case kTeal: return g.teal;
        case kGreen: return g.green;
        case kAmber: return g.amber;
        case kRed: return g.red;
        case kViolet: return g.violet;
        default: return colour;
    }
}

// The colour stops in the reading's own units. Power has no fixed units (5 W radio or 200 W amplifier), so it is placed along the range.
std::vector<ValueStop> Suited(MeterKind kind, double lo, double hi) {
    const auto along = [lo, hi](double f) { return lo + (hi - lo) * f; };
    switch (kind) {
        case MeterKind::Signal: return {{-121, kBlue}, {-97, kCyan}, {-85, kGreen}, {-73, kGreen}, {-63, kAmber}, {-43, kRed}};   // dBm, S9 = -73
        case MeterKind::Mic: return {{-22, kSlate}, {-14, kGreen}, {-5, kGreen}, {-2, kAmber}, {0, kRed}};
        case MeterKind::Level: return {{-30, kTeal}, {-6, kTeal}, {-1, kAmber}, {2, kRed}};
        case MeterKind::GainReduction: return {{0, kTeal}, {8, kTeal}, {14, kAmber}, {20, kRed}};
        case MeterKind::Power: return {{along(0.0), kTeal}, {along(0.55), kGreen}, {along(0.78), kAmber}, {along(0.92), kRed}};
        case MeterKind::Swr: return {{1.0, kGreen}, {1.5, kGreen}, {1.75, kAmber}, {2.0, kAmber}, {2.2, kRed}};
        case MeterKind::Temperature: return {{30, kBlue}, {45, kCyan}, {55, kAmber}, {65, kRed}};   // degrees C
        case MeterKind::Audio: return {{-60, kSlate}, {-30, kGreen}, {-9, kGreen}, {-5, kAmber}, {-1, kRed}};
        case MeterKind::Adc: return {{-120, kBlue}, {-60, kGreen}, {-14, kGreen}, {-9, kAmber}, {-5, kRed}};   // dBFS
        case MeterKind::Agc: return {{along(0.0), kBlue}, {along(0.5), kCyan}, {along(1.0), kViolet}};
        case MeterKind::None: break;
    }
    return {};
}

const char* Key(MeterKind kind) {
    static const char* keys[] = {"none", "signal", "mic", "level", "gain", "power", "swr", "temperature", "audio", "adc", "agc"};
    return keys[static_cast<int>(kind)];
}

const char* Name(MeterKind kind) {
    static const char* names[] = {"Other", "Signal strength", "Microphone", "Processing levels", "Gain reduction", "Power", "SWR", "Temperature",
                                  "Audio level", "Radio input (ADC)", "AGC"};
    return names[static_cast<int>(kind)];
}

// Read at every repaint, so kept in memory rather than read from the settings each time.
std::map<MeterKind, QString>& Choices() {
    static std::map<MeterKind, QString> choices;
    return choices;
}

QGradientStops Stops(MeterKind kind, double lo, double hi) {
    const QString choice = kind == MeterKind::None ? QString("shared") : MeterGradientChoice(kind);
    if (!choice.isEmpty() && choice != "shared") {
        if (const CustomGradient* own = CustomGradientLibrary::Instance().FindById(choice)) {
            QGradientStops stops;
            for (const auto& s : own->stops) stops.append({std::clamp(s.offset, 0.0, 1.0), QColor(s.r, s.g, s.b)});
            std::sort(stops.begin(), stops.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            return stops;
        }
    }
    if (choice == "shared" || hi <= lo) return MeterWidget::CurrentMeterGradient(1).stops();
    // Stops outside the range are cut at its ends, with the colour the gradient has there.
    std::vector<ValueStop> suited = Suited(kind, lo, hi);
    for (const Glow& glow : kGlows)
        if (choice == glow.id)
            for (ValueStop& s : suited) s.colour = Recolour(s.colour, glow);
    const auto colourAt = [&suited](double value) {
        if (value <= suited.front().at) return QColor(suited.front().colour);
        for (size_t i = 0; i + 1 < suited.size(); ++i) {
            if (value > suited[i + 1].at) continue;
            const double t = (value - suited[i].at) / (suited[i + 1].at - suited[i].at);
            const QColor a(suited[i].colour), b(suited[i + 1].colour);
            return QColor(static_cast<int>(std::lround(a.red() + t * (b.red() - a.red()))), static_cast<int>(std::lround(a.green() + t * (b.green() - a.green()))),
                          static_cast<int>(std::lround(a.blue() + t * (b.blue() - a.blue()))));
        }
        return QColor(suited.back().colour);
    };
    QGradientStops stops{{0.0, colourAt(lo)}};
    for (const ValueStop& s : suited)
        if (s.at > lo && s.at < hi) stops.append({(s.at - lo) / (hi - lo), QColor(s.colour)});
    stops.append({1.0, colourAt(hi)});
    return stops;
}

} // namespace

QLinearGradient MeterGradient(MeterKind kind, double lo, double hi, const QPointF& from, const QPointF& to) {
    QLinearGradient gradient(from, to);
    gradient.setStops(Stops(kind, lo, hi));
    return gradient;
}

QColor MeterColorAt(MeterKind kind, double lo, double hi, double fraction) {
    const QGradientStops stops = Stops(kind, lo, hi);
    if (stops.isEmpty()) return QColor(kGreen);
    fraction = std::clamp(fraction, 0.0, 1.0);
    if (fraction <= stops.front().first) return stops.front().second;
    for (int i = 0; i + 1 < stops.size(); ++i) {
        if (fraction > stops[i + 1].first) continue;
        const double span = stops[i + 1].first - stops[i].first;
        const double t = span > 0.0 ? (fraction - stops[i].first) / span : 0.0;
        const QColor a = stops[i].second, b = stops[i + 1].second;
        return QColor::fromRgbF(static_cast<float>(a.redF() + t * (b.redF() - a.redF())), static_cast<float>(a.greenF() + t * (b.greenF() - a.greenF())),
                                static_cast<float>(a.blueF() + t * (b.blueF() - a.blueF())));
    }
    return stops.back().second;
}

bool TronLook(MeterKind kind) {
    const QString choice = kind == MeterKind::None ? QString("shared") : MeterGradientChoice(kind);
    if (choice == "tron") return true;
    if (choice != "shared") return false;
    const QString own = qApp->property("MeterGradientSelectedId").toString();
    if (!own.isEmpty() && CustomGradientLibrary::Instance().FindById(own)) return false;
    return qApp->property("MeterGradientPreset").toString() == "Tron";
}

void DrawTronGrid(QPainter& p, const QRectF& area) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(QPen(QColor(24, 231, 255, 55), 0));
    for (double x = area.left(); x <= area.right(); x += 10.0) p.drawLine(QPointF(x, area.top()), QPointF(x, area.bottom()));
    const double rows = std::max(2.0, std::round(area.height() / 10.0));   // about square, also behind the tall bars
    for (int i = 0; i <= static_cast<int>(rows); ++i) {
        const double y = area.top() + area.height() * i / rows;
        p.drawLine(QPointF(area.left(), y), QPointF(area.right(), y));
    }
    p.restore();
}

void DrawTronGlow(QPainter& p, const QRectF& lit, const QLinearGradient& colours) {
    if (lit.width() <= 0.0 || lit.height() <= 0.0) return;
    QLinearGradient soft = colours;
    QGradientStops stops = colours.stops();
    for (auto& stop : stops) stop.second.setAlpha(42);
    soft.setStops(stops);
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(Qt::NoPen);
    p.setBrush(soft);
    for (const double grow : {4.5, 3.0, 1.5}) p.drawRoundedRect(lit.adjusted(-grow, -grow, grow, grow), grow + 1.0, grow + 1.0);
    p.restore();
}

void DrawTronArcGrid(QPainter& p, const QRectF& arc, double width, double start, double sweep) {
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(24, 231, 255, 60), 0));
    const double reach = width / 2.0 + 3.0;
    for (const double out : {-reach, reach})
        p.drawArc(arc.adjusted(-out, -out, out, out), static_cast<int>(std::lround(start * 16)), static_cast<int>(std::lround(-sweep * 16)));
    const QPointF centre = arc.center();
    const double radius = arc.width() / 2.0;
    constexpr int kSpokes = 16;
    for (int i = 0; i <= kSpokes; ++i) {
        const double angle = (start - sweep * i / kSpokes) * 3.14159265358979 / 180.0;
        const QPointF way(std::cos(angle), -std::sin(angle));
        p.drawLine(centre + way * std::max(0.0, radius - reach), centre + way * (radius + reach));
    }
    p.restore();
}

void DrawTronArcGlow(QPainter& p, const QRectF& arc, double width, double fraction, const std::function<QColor(double)>& colourAt,
                     double start, double sweep) {
    fraction = std::clamp(fraction, 0.0, 1.0);
    if (fraction <= 0.0) return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setBrush(Qt::NoBrush);
    const int pieces = std::max(1, static_cast<int>(std::ceil(fraction * 16)));
    for (int i = 0; i < pieces; ++i) {
        const double from = fraction * i / pieces, to = fraction * (i + 1) / pieces;
        QColor colour = colourAt((from + to) / 2.0);
        colour.setAlpha(42);
        for (const double grow : {9.0, 6.0, 3.0}) {
            p.setPen(QPen(colour, width + grow, Qt::SolidLine, Qt::FlatCap));
            p.drawArc(arc, static_cast<int>(std::lround((start - from * sweep) * 16)), static_cast<int>(std::lround(-(to - from) * sweep * 16)));
        }
    }
    p.restore();
}

void FillMeterBar(QPainter& p, const QRectF& track, double fraction, MeterKind kind, double lo, double hi, bool upright) {
    fraction = std::clamp(fraction, 0.0, 1.0);
    const bool tron = TronLook(kind);
    if (tron) DrawTronGrid(p, upright ? track : track.adjusted(0, -4, 0, 4));
    if (fraction <= 0.0) return;
    QRectF fill = track;
    if (upright) fill.setTop(track.bottom() - track.height() * fraction);
    else fill.setWidth(track.width() * fraction);
    const QLinearGradient colours = MeterGradient(kind, lo, hi, upright ? track.bottomLeft() : track.topLeft(), upright ? track.topLeft() : track.topRight());
    if (tron) DrawTronGlow(p, fill, colours);
    p.fillRect(fill, colours);
}

void DrawMeterArc(QPainter& p, const QRectF& arc, double width, double fraction, MeterKind kind, double lo, double hi) {
    fraction = std::clamp(fraction, 0.0, 1.0);
    p.save();
    p.setBrush(Qt::NoBrush);
    if (TronLook(kind)) {
        DrawTronArcGrid(p, arc, width);
        DrawTronArcGlow(p, arc, width, fraction, [&](double f) { return MeterColorAt(kind, lo, hi, f); });
    }
    constexpr int kSteps = 60;
    for (int i = 0; i < kSteps && i < fraction * kSteps; ++i) {
        const double from = static_cast<double>(i) / kSteps;
        const double to = std::min(fraction, static_cast<double>(i + 1) / kSteps);
        p.setPen(QPen(MeterColorAt(kind, lo, hi, (from + to) / 2.0), width, Qt::SolidLine, Qt::FlatCap));
        const double overlap = i + 1 < fraction * kSteps ? 0.6 : 0.0;   // degrees: hides the seams between the pieces
        p.drawArc(arc, static_cast<int>(std::lround((180.0 - from * 180.0) * 16)), static_cast<int>(std::lround(-((to - from) * 180.0 + overlap) * 16)));
    }
    p.restore();
}

QString MeterGradientChoice(MeterKind kind) {
    auto found = Choices().find(kind);
    if (found == Choices().end()) found = Choices().emplace(kind, QSettings().value(QString("meters/gradient/%1").arg(Key(kind))).toString()).first;
    return found->second;
}

void SetMeterGradientChoice(MeterKind kind, const QString& choice) {
    Choices()[kind] = choice;
    QSettings().setValue(QString("meters/gradient/%1").arg(Key(kind)), choice);
}

void AddMeterColourMenu(QMenu& menu, std::initializer_list<MeterKind> kinds, std::function<void()> changed) {
    auto* colours = menu.addMenu("Meter colours");
    colours->setToolTipsVisible(true);
    const std::vector<MeterKind> list(kinds);
    const auto apply = [changed](const std::vector<MeterKind>& which, const QString& choice) {
        for (MeterKind kind : which) SetMeterGradientChoice(kind, choice);
        for (QWidget* widget : QApplication::allWidgets()) widget->update();
        if (changed) changed();
    };
    const auto add = [](QMenu* to, const QString& name, const QString& tip, std::function<void()> chosen) {
        QAction* action = to->addAction(name);
        action->setToolTip("<qt>" + tip + "</qt>");
        QObject::connect(action, &QAction::triggered, to, [chosen] { chosen(); });
        return action;
    };
    add(colours, "All suited to their reading", "Each meter gets colours that fit what it measures.", [apply, list] { apply(list, QString()); });
    add(colours, "All use the shared gradient", "These meters all use the Meters Gradient chosen in Settings > Display > Appearance.",
        [apply, list] { apply(list, "shared"); });
    colours->addSeparator();
    for (const Glow& glow : kGlows)
        add(colours, QString("All %1").arg(glow.name), glow.tip, [apply, list, id = QString(glow.id)] { apply(list, id); });
    colours->addSeparator();
    for (MeterKind kind : list) {
        auto* sub = colours->addMenu(QString::fromLatin1(Name(kind)));
        sub->setToolTipsVisible(true);
        auto* group = new QActionGroup(sub);
        const QString current = MeterGradientChoice(kind);
        const auto choice = [&](const QString& name, const QString& tip, const QString& value) {
            QAction* action = add(sub, name, tip, [apply, kind, value] { apply({kind}, value); });
            action->setCheckable(true);
            action->setChecked(current == value);
            group->addAction(action);
        };
        choice("Suited to this reading", "Colours that change at the values that matter for this reading.", QString());
        choice("Shared meters gradient", "The Meters Gradient chosen in Settings > Display > Appearance.", "shared");
        sub->addSeparator();
        for (const Glow& glow : kGlows) choice(glow.name, glow.tip, glow.id);
        if (!CustomGradientLibrary::Instance().Gradients().isEmpty()) sub->addSeparator();
        for (const CustomGradient& own : CustomGradientLibrary::Instance().Gradients())
            choice(own.name, "A gradient from your gradient library.", own.id);
    }
}

} // namespace hl2::gui
