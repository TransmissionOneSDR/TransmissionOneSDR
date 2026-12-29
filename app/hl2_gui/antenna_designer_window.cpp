#include "antenna_designer_window.hpp"
#include "window_options_menu.hpp"
#include "swr_looks.hpp"
#include <QMenu>

#include <algorithm>
#include <cmath>

#include <QCloseEvent>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QTextEdit>
#include <QTimer>
#include <QShowEvent>
#include <QHideEvent>
#include <QVBoxLayout>
#include <QWidget>

#include "main_window.hpp"
#include "theme.hpp"
#include "window_placement.hpp"

namespace hl2::gui {

namespace {
using hl2::antenna::AntennaType;
using hl2::antenna::GroundQuality;
using hl2::antenna::SwrPoint;

// The predicted SWR curve (a line) with the analyzer's measured points (dots) laid over it.
class SwrCompareChart : public QWidget {
public:
    explicit SwrCompareChart(QWidget* parent) : QWidget(parent) {
        setMinimumSize(360, 220);
        _look = LoadSwrLook();
        setToolTip("<qt>Predicted SWR (line) and your analyzer measurements (dots). Right-click the window for Chart look: the line graph, a colour strip or bars. The same choice is used by the Antenna Analyzer's chart.</qt>");
    }
    void AddLookMenu(QMenu& menu) {
        AddSwrLookMenu(menu, _look, [this](int i) { _look = i; SaveSwrLook(i); update(); });
    }

    void SetData(std::vector<SwrPoint> predicted, std::vector<SwrPoint> measured, double startMhz, double stopMhz, double designMhz) {
        _predicted = std::move(predicted);
        _measured = std::move(measured);
        _start = startMhz;
        _stop = stopMhz;
        _design = designMhz;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        _look = LoadSwrLook();   // another window may have changed the shared look
        if (_look != 0) {   // colour strip or bars: the measurements if there are any, else the predicted curve
            const std::vector<SwrPoint>& src = _measured.empty() ? _predicted : _measured;
            std::vector<std::pair<double, double>> pts;
            for (const auto& m : src) if (m.frequencyMhz >= _start && m.frequencyMhz <= _stop) pts.push_back({m.frequencyMhz, m.swr});
            PaintSwrLook(p, rect(), _look, std::move(pts), _start, _stop, "Nothing to show yet.");
            return;
        }
        p.fillRect(rect(), QColor("#14161a"));
        const QRectF plot(46, 10, width() - 58, height() - 38);
        constexpr double kMaxSwr = 6.0;
        auto xOf = [&](double mhz) { return plot.left() + (mhz - _start) / (_stop - _start) * plot.width(); };
        auto yOf = [&](double swr) { return plot.bottom() - (std::clamp(swr, 1.0, kMaxSwr) - 1.0) / (kMaxSwr - 1.0) * plot.height(); };

        p.setFont(QFont("Segoe UI", 8));
        for (double swr : {1.0, 1.5, 2.0, 3.0, 4.0, 6.0}) {
            p.setPen(QPen(swr == 2.0 ? QColor(224, 160, 48, 150) : QColor(255, 255, 255, 40), 1, swr == 2.0 ? Qt::DashLine : Qt::SolidLine));
            p.drawLine(QPointF(plot.left(), yOf(swr)), QPointF(plot.right(), yOf(swr)));
            p.setPen(QColor("#9a9aa0"));
            p.drawText(QRectF(0, yOf(swr) - 8, plot.left() - 4, 16), Qt::AlignRight | Qt::AlignVCenter, QString::number(swr, 'f', swr == 1.5 ? 1 : 0) + ":1");
        }
        if (_stop > _start) {
            const int steps = 4;
            for (int i = 0; i <= steps; ++i) {
                const double mhz = _start + (_stop - _start) * i / steps;
                p.setPen(QColor("#9a9aa0"));
                p.drawText(QRectF(xOf(mhz) - 30, plot.bottom() + 4, 60, 14), Qt::AlignHCenter, QString::number(mhz, 'f', 3));
            }
            p.setPen(QPen(QColor(255, 255, 255, 90), 1, Qt::DotLine));   // the design frequency
            p.drawLine(QPointF(xOf(_design), plot.top()), QPointF(xOf(_design), plot.bottom()));
        }
        p.setPen(QColor(255, 255, 255, 120));
        p.drawRect(plot);

        if (_predicted.size() > 1 && _stop > _start) {
            p.setPen(QPen(AccentColorFor(this), 2));
            for (size_t i = 1; i < _predicted.size(); ++i) {
                p.drawLine(QPointF(xOf(_predicted[i - 1].frequencyMhz), yOf(_predicted[i - 1].swr)), QPointF(xOf(_predicted[i].frequencyMhz), yOf(_predicted[i].swr)));
            }
        }
        p.setPen(Qt::NoPen);
        p.setBrush(QColor("#ffffff"));
        for (const auto& m : _measured) {
            if (m.frequencyMhz < _start || m.frequencyMhz > _stop) continue;
            p.drawEllipse(QPointF(xOf(m.frequencyMhz), yOf(m.swr)), 2.5, 2.5);
        }
        p.setPen(QColor("#9a9aa0"));
        p.drawText(QRectF(plot.left() + 6, plot.top() + 2, plot.width() - 12, 16), Qt::AlignLeft,
                   _measured.empty() ? "Line: predicted. Press Use analyzer sweep to add your measurements (dots)." : "Line: predicted    Dots: measured");
    }

private:
    std::vector<SwrPoint> _predicted;
    std::vector<SwrPoint> _measured;
    double _start = 0.0, _stop = 1.0, _design = 0.5;
    int _look = 0;
};

// A simple line drawing of the chosen antenna (wire in the accent colour, feed point in orange, ground grey). Drawn on a 300 x 110
// canvas that is scaled to fit; the beams are shown from above with the beam pointing up the page or to the right as labelled.
class AntennaIllustration : public QWidget {
public:
    explicit AntennaIllustration(QWidget* parent) : QWidget(parent) { setFixedHeight(140); }

    void SetType(AntennaType type) {
        _type = type;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);
        p.fillRect(rect(), QColor("#14161a"));
        const double s = std::min(width() / 300.0, (height() - 8) / 110.0);
        p.translate((width() - 300.0 * s) / 2.0, 4.0 + (height() - 8 - 110.0 * s) / 2.0);
        p.scale(s, s);

        const QColor wire = AccentColorFor(this);
        const QColor grey("#6c6e75");
        const QColor feed("#e0a030");
        const QPen wirePen(wire, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        const QPen supportPen(grey, 1.4);
        const QPen feedLinePen(grey, 1.2, Qt::DashLine);
        auto ground = [&] {
            p.setPen(QPen(grey, 1.6));
            p.drawLine(QPointF(10, 100), QPointF(290, 100));
            p.setPen(QPen(QColor(108, 110, 117, 120), 1));
            for (int x = 14; x < 290; x += 12) p.drawLine(QPointF(x, 100), QPointF(x - 5, 106));
        };
        auto feedDot = [&](QPointF c) {
            p.setPen(QPen(QColor("#14161a"), 1));
            p.setBrush(feed);
            p.drawEllipse(c, 4.0, 4.0);
            p.setBrush(Qt::NoBrush);
        };
        bool gallery = false;   // the loop types draw a row of feed-point variants instead of one picture
        constexpr double kPanelX[4] = {37.5, 112.5, 187.5, 262.5};   // centres of the four variants in a gallery row
        // One variant in the row: the label under it, its polarization (orange when vertical) and, if given, the take-off angle.
        auto panel = [&](double cx, const QString& name, const QString& polarization, const QString& angle, bool vertical, bool assumed) {
            if (assumed) {
                p.setPen(QPen(grey, 1, Qt::DashLine));
                p.setBrush(Qt::NoBrush);
                p.drawRoundedRect(QRectF(cx - 36, 14, 72, 88), 4, 4);
            }
            p.setFont(QFont("Segoe UI", 7));
            p.setPen(QColor("#c8c8cc"));
            p.drawText(QRectF(cx - 40, 69, 80, 14), Qt::AlignCenter | Qt::TextDontClip, name);
            p.setPen(vertical ? feed : wire);
            p.drawText(QRectF(cx - 40, 80, 80, 14), Qt::AlignCenter | Qt::TextDontClip, polarization);
            p.setPen(QColor("#9a9aa0"));
            p.drawText(QRectF(cx - 40, 91, 80, 14), Qt::AlignCenter | Qt::TextDontClip, angle);
        };
        auto line = [&](QPointF a, QPointF b, const QPen& pen) {
            p.setPen(pen);
            p.drawLine(a, b);
        };
        auto text = [&](QPointF at, const QString& t, Qt::Alignment align = Qt::AlignHCenter) {
            p.setPen(QColor("#9a9aa0"));
            p.setFont(QFont("Segoe UI", 7));
            // The point is the centre, the right end or the left end of the text, by alignment; the box is wide and never clips.
            const double x = align & Qt::AlignRight ? at.x() - 300 : align & Qt::AlignLeft ? at.x() : at.x() - 150;
            p.drawText(QRectF(x, at.y() - 7, 300, 14), align | Qt::AlignVCenter | Qt::TextDontClip, t);
        };
        auto box = [&](QRectF r, const QString& label) {
            p.setPen(QPen(grey, 1.2));
            p.setBrush(QColor("#22252b"));
            p.drawRect(r);
            p.setBrush(Qt::NoBrush);
            p.setFont(QFont("Segoe UI", 6));
            p.setPen(QColor("#c8c8cc"));
            p.drawText(r, Qt::AlignCenter, label);
        };
        auto arrow = [&](QPointF from, QPointF to, const QString& label, QPointF labelAt) {
            p.setPen(QPen(feed, 1.6));
            p.drawLine(from, to);
            const QPointF d = to - from;
            const double len = std::hypot(d.x(), d.y());
            const QPointF u(d.x() / len, d.y() / len);
            const QPointF n(-u.y(), u.x());
            p.drawLine(to, to - u * 7 + n * 3.5);
            p.drawLine(to, to - u * 7 - n * 3.5);
            text(labelAt, label);
        };
        // A beam seen from above: boom plus parallel elements; each element is a vertical line at x with the given half-length.
        auto element = [&](double x, double half, bool driven) {
            p.setPen(wirePen);
            if (driven) {
                p.drawLine(QPointF(x, 55 - half), QPointF(x, 51));
                p.drawLine(QPointF(x, 59), QPointF(x, 55 + half));
            } else {
                p.drawLine(QPointF(x, 55 - half), QPointF(x, 55 + half));
            }
        };

        switch (_type) {
        case AntennaType::Dipole:
            ground();
            line({40, 100}, {40, 28}, supportPen);
            line({260, 100}, {260, 28}, supportPen);
            line({40, 28}, {147, 28}, wirePen);
            line({153, 28}, {260, 28}, wirePen);
            line({150, 30}, {150, 100}, feedLinePen);
            feedDot({150, 28});
            text({150, 14}, "Half-wave dipole, centre fed");
            break;
        case AntennaType::InvertedV:
            ground();
            line({150, 100}, {150, 22}, supportPen);
            line({150, 22}, {52, 80}, wirePen);
            line({150, 22}, {248, 80}, wirePen);
            line({150, 26}, {150, 100}, feedLinePen);
            feedDot({150, 22});
            line({52, 80}, {52, 100}, QPen(grey, 1, Qt::DotLine));
            line({248, 80}, {248, 100}, QPen(grey, 1, Qt::DotLine));
            text({150, 8}, "Inverted-V: centre high, ends drooping");
            break;
        case AntennaType::EndFedHalfWave:
            ground();
            line({260, 100}, {260, 34}, supportPen);
            line({50, 34}, {260, 34}, wirePen);
            feedDot({50, 34});
            box({34, 50, 32, 14}, "49:1");
            line({50, 38}, {50, 50}, supportPen);
            line({50, 64}, {50, 100}, feedLinePen);
            text({150, 14}, "End-fed half-wave with matching transformer");
            break;
        case AntennaType::OffCentreFed:
            ground();
            line({40, 100}, {40, 30}, supportPen);
            line({260, 100}, {260, 30}, supportPen);
            line({40, 30}, {260, 30}, wirePen);
            feedDot({113, 30});
            box({97, 48, 32, 14}, "4:1");
            line({113, 34}, {113, 48}, supportPen);
            line({113, 62}, {113, 100}, feedLinePen);
            text({76, 20}, "short leg");
            text({186, 20}, "long leg");
            text({150, 8}, "Off-centre-fed dipole (fed one third along)");
            break;
        case AntennaType::QuarterWaveVertical:
            ground();
            line({150, 86}, {150, 14}, wirePen);
            feedDot({150, 88});
            line({150, 88}, {62, 97}, wirePen);
            line({150, 88}, {238, 97}, wirePen);
            line({150, 88}, {96, 99}, wirePen);
            line({150, 88}, {204, 99}, wirePen);
            text({150, 8}, "Quarter-wave vertical with radials", Qt::AlignHCenter);
            break;
        case AntennaType::FullWaveLoop: {
            gallery = true;
            text({150, 6}, "Full-wave loop feed points and polarization");
            const double top = 20, bot = 60, mid = 40;
            // 1: square, fed at the bottom
            panel(kPanelX[0], "bottom feed", "horizontal", "", false, true);
            p.setPen(wirePen);
            p.drawRect(QRectF(kPanelX[0] - 18, top, 36, bot - top));
            p.setPen(QPen(QColor("#14161a"), 2.4));
            p.drawLine(QPointF(kPanelX[0] - 4, bot), QPointF(kPanelX[0] + 4, bot));
            feedDot({kPanelX[0], bot});
            // 2: square, fed at the side
            panel(kPanelX[1], "side feed", "vertical", "", true, false);
            p.setPen(wirePen);
            p.drawRect(QRectF(kPanelX[1] - 18, top, 36, bot - top));
            p.setPen(QPen(QColor("#14161a"), 2.4));
            p.drawLine(QPointF(kPanelX[1] + 18, mid - 4), QPointF(kPanelX[1] + 18, mid + 4));
            feedDot({kPanelX[1] + 18, mid});
            // 3: diamond, fed at the bottom corner
            panel(kPanelX[2], "diamond, bottom", "horizontal", "", false, false);
            p.setPen(wirePen);
            p.drawLine(QPointF(kPanelX[2], top - 2), QPointF(kPanelX[2] + 22, mid));
            p.drawLine(QPointF(kPanelX[2], top - 2), QPointF(kPanelX[2] - 22, mid));
            p.drawLine(QPointF(kPanelX[2] + 22, mid), QPointF(kPanelX[2] + 2, bot + 1));
            p.drawLine(QPointF(kPanelX[2] - 22, mid), QPointF(kPanelX[2] - 2, bot + 1));
            feedDot({kPanelX[2], bot + 2});
            // 4: diamond, fed at the side corner
            panel(kPanelX[3], "diamond, side", "vertical", "", true, false);
            p.setPen(wirePen);
            p.drawLine(QPointF(kPanelX[3], top - 2), QPointF(kPanelX[3] + 19, mid - 3));
            p.drawLine(QPointF(kPanelX[3], bot + 2), QPointF(kPanelX[3] + 19, mid + 3));
            p.drawLine(QPointF(kPanelX[3], top - 2), QPointF(kPanelX[3] - 22, mid));
            p.drawLine(QPointF(kPanelX[3], bot + 2), QPointF(kPanelX[3] - 22, mid));
            feedDot({kPanelX[3] + 22, mid});
            break;
        }
        case AntennaType::DeltaLoop: {
            gallery = true;
            text({150, 6}, "Delta loop feed points, polarization and take-off angle");
            const double top = 20, bot = 62, h = 22;
            // A: apex up, fed at the apex
            panel(kPanelX[0], "A  apex feed", "horizontal", "moderately high", false, false);
            p.setPen(wirePen);
            p.drawLine(QPointF(kPanelX[0] - h, bot), QPointF(kPanelX[0] - 2, top + 2));
            p.drawLine(QPointF(kPanelX[0] + 2, top + 2), QPointF(kPanelX[0] + h, bot));
            p.drawLine(QPointF(kPanelX[0] - h, bot), QPointF(kPanelX[0] + h, bot));
            feedDot({kPanelX[0], top});
            // B: apex up, fed at the middle of the low side (the one the designer assumes)
            panel(kPanelX[1], "B  low-side feed", "horizontal", "high", false, true);
            p.setPen(wirePen);
            p.drawLine(QPointF(kPanelX[1], top), QPointF(kPanelX[1] - h, bot));
            p.drawLine(QPointF(kPanelX[1], top), QPointF(kPanelX[1] + h, bot));
            p.drawLine(QPointF(kPanelX[1] - h, bot), QPointF(kPanelX[1] - 4, bot));
            p.drawLine(QPointF(kPanelX[1] + 4, bot), QPointF(kPanelX[1] + h, bot));
            feedDot({kPanelX[1], bot});
            // C: apex down, fed at the apex
            panel(kPanelX[2], "C  apex down", "horizontal", "moderately high", false, false);
            p.setPen(wirePen);
            p.drawLine(QPointF(kPanelX[2] - h, top), QPointF(kPanelX[2] + h, top));
            p.drawLine(QPointF(kPanelX[2] - h, top), QPointF(kPanelX[2] - 2, bot - 3));
            p.drawLine(QPointF(kPanelX[2] + h, top), QPointF(kPanelX[2] + 2, bot - 3));
            feedDot({kPanelX[2], bot - 1});
            // D: apex up, fed at a lower corner
            panel(kPanelX[3], "D  corner feed", "vertical", "low", true, false);
            p.setPen(wirePen);
            p.drawLine(QPointF(kPanelX[3], top), QPointF(kPanelX[3] - h, bot));
            p.drawLine(QPointF(kPanelX[3], top), QPointF(kPanelX[3] + h - 2, bot - 6));
            p.drawLine(QPointF(kPanelX[3] - h, bot), QPointF(kPanelX[3] + h - 6, bot));
            feedDot({kPanelX[3] + h, bot});
            break;
        }
        case AntennaType::Yagi2:
            element(110, 42, false);
            element(180, 38, true);
            line({60, 55}, {240, 55}, supportPen);
            arrow({205, 55}, {262, 55}, "beam", {262, 70});
            text({110, 105}, "reflector");
            text({180, 105}, "driven");
            feedDot({180, 55});
            text({120, 8}, "2-element Yagi (from above)");
            break;
        case AntennaType::Yagi3:
            element(90, 42, false);
            element(150, 38, true);
            element(210, 34, false);
            line({50, 55}, {235, 55}, supportPen);
            arrow({230, 55}, {280, 55}, "beam", {274, 70});
            text({90, 105}, "reflector");
            text({150, 105}, "driven");
            text({210, 105}, "director");
            feedDot({150, 55});
            text({110, 8}, "3-element Yagi (from above)");
            break;
        case AntennaType::Moxon: {
            p.setPen(wirePen);
            // driven element at the front (top), reflector at the back; the tips of both bend towards each other.
            p.drawLine(QPointF(82, 34), QPointF(146, 34));
            p.drawLine(QPointF(154, 34), QPointF(218, 34));
            p.drawLine(QPointF(82, 34), QPointF(82, 56));
            p.drawLine(QPointF(218, 34), QPointF(218, 56));
            p.drawLine(QPointF(82, 88), QPointF(218, 88));
            p.drawLine(QPointF(82, 88), QPointF(82, 62));
            p.drawLine(QPointF(218, 88), QPointF(218, 62));
            feedDot({150, 34});
            arrow({150, 64}, {150, 46}, "beam", {172, 54});
            text({76, 34}, "driven", Qt::AlignRight);
            text({76, 88}, "reflector", Qt::AlignRight);
            text({150, 104}, "Moxon rectangle (from above)");
            break;
        }
        case AntennaType::Quad2: {
            gallery = true;
            text({150, 6}, "2-element quad feed points (reflector left, beam to the right)");
            const double top = 22, bot = 52, mid = 37, hw = 12, off = 20;
            auto square = [&](double x, bool driven, bool side) {
                p.setPen(wirePen);
                p.drawRect(QRectF(x - hw, top, 2 * hw, bot - top));
                if (!driven) return;
                p.setPen(QPen(QColor("#14161a"), 2.4));
                if (side) { p.drawLine(QPointF(x + hw, mid - 4), QPointF(x + hw, mid + 4)); feedDot({x + hw, mid}); }
                else      { p.drawLine(QPointF(x - 4, bot), QPointF(x + 4, bot)); feedDot({x, bot}); }
            };
            auto diamond = [&](double x, bool driven, bool side) {
                p.setPen(wirePen);
                p.drawLine(QPointF(x, top - 2), QPointF(x + hw + 2, mid));
                p.drawLine(QPointF(x, top - 2), QPointF(x - hw - 2, mid));
                p.drawLine(QPointF(x + hw + 2, mid), QPointF(x, bot + 2));
                p.drawLine(QPointF(x - hw - 2, mid), QPointF(x, bot + 2));
                if (driven) feedDot(side ? QPointF(x + hw + 2, mid) : QPointF(x, bot + 2));
            };
            const char* names[4] = {"bottom feed", "side feed", "diamond, bottom", "diamond, side"};
            for (int i = 0; i < 4; ++i) {
                const bool vert = (i % 2) == 1;
                panel(kPanelX[i], names[i], vert ? "vertical" : "horizontal", "", vert, i == 0);
                line({kPanelX[i] - off, mid}, {kPanelX[i] + off, mid}, supportPen);
                if (i < 2) { square(kPanelX[i] - off, false, false); square(kPanelX[i] + off, true, vert); }
                else { diamond(kPanelX[i] - off, false, false); diamond(kPanelX[i] + off, true, vert); }
            }
            break;
        }
        case AntennaType::DeltaBeam2: {
            gallery = true;
            text({150, 6}, "2-element delta loop beam feed points (reflector left, beam to the right)");
            const double top = 20, bot = 58, h = 11, off = 15, mid = 40;
            auto tri = [&](double x, int variant, bool driven) {
                p.setPen(wirePen);
                const bool down = variant == 2;
                const double ay = down ? bot : top, by = down ? top : bot;
                if (!driven) {
                    p.drawLine(QPointF(x, ay), QPointF(x - h, by));
                    p.drawLine(QPointF(x, ay), QPointF(x + h, by));
                    p.drawLine(QPointF(x - h, by), QPointF(x + h, by));
                    return;
                }
                if (variant == 0 || variant == 2) {   // fed at the apex
                    p.drawLine(QPointF(x - 2, ay), QPointF(x - h, by));
                    p.drawLine(QPointF(x + 2, ay), QPointF(x + h, by));
                    p.drawLine(QPointF(x - h, by), QPointF(x + h, by));
                    feedDot({x, ay});
                } else if (variant == 1) {            // fed at the middle of the low side
                    p.drawLine(QPointF(x, ay), QPointF(x - h, by));
                    p.drawLine(QPointF(x, ay), QPointF(x + h, by));
                    p.drawLine(QPointF(x - h, by), QPointF(x - 4, by));
                    p.drawLine(QPointF(x + 4, by), QPointF(x + h, by));
                    feedDot({x, by});
                } else {                              // fed at a lower corner
                    p.drawLine(QPointF(x, ay), QPointF(x - h, by));
                    p.drawLine(QPointF(x, ay), QPointF(x + h, by));
                    p.drawLine(QPointF(x - h, by), QPointF(x + h - 4, by));
                    feedDot({x + h, by});
                }
            };
            const char* names[4] = {"A  apex feed", "B  low-side feed", "C  apex down", "D  corner feed"};
            const char* polar[4] = {"horizontal", "horizontal", "horizontal", "vertical"};
            for (int i = 0; i < 4; ++i) {
                panel(kPanelX[i], names[i], polar[i], "", i == 3, i == 1);
                line({kPanelX[i] - off, mid}, {kPanelX[i] + off, mid}, supportPen);
                tri(kPanelX[i] - off, i, false);
                tri(kPanelX[i] + off, i, true);
            }
            break;
        }
        case AntennaType::JPole:
            ground();
            line({150, 100}, {150, 84}, supportPen);
            line({138, 84}, {162, 84}, wirePen);
            line({138, 84}, {138, 14}, wirePen);
            line({162, 84}, {162, 62}, wirePen);
            line({138, 76}, {162, 76}, feedLinePen);
            feedDot({162, 76});
            text({130, 34}, "long element", Qt::AlignRight);
            text({170, 68}, "short stub", Qt::AlignLeft);
            text({150, 6}, "J-pole: half-wave on a quarter-wave stub");
            break;
        case AntennaType::VerticalDipole:
            ground();
            line({110, 100}, {110, 20}, supportPen);
            line({110, 20}, {150, 20}, supportPen);
            line({150, 20}, {150, 51}, wirePen);
            line({150, 59}, {150, 90}, wirePen);
            line({150, 55}, {214, 55}, feedLinePen);
            line({214, 55}, {214, 100}, feedLinePen);
            feedDot({150, 55});
            text({158, 34}, "top half", Qt::AlignLeft);
            text({158, 76}, "bottom half", Qt::AlignLeft);
            text({150, 8}, "Vertical dipole, centre fed");
            break;
        case AntennaType::GroundPlane:
        case AntennaType::FiveEighthWave: {
            ground();
            const bool long58 = _type == AntennaType::FiveEighthWave;
            line({150, 100}, {150, 68}, supportPen);
            line({150, 64}, {150, long58 ? 16.0 : 30.0}, wirePen);
            line({150, 68}, {104, 92}, wirePen);
            line({150, 68}, {196, 92}, wirePen);
            line({150, 68}, {128, 86}, wirePen);
            line({150, 68}, {172, 86}, wirePen);
            if (long58) box({141, 54, 18, 10}, "coil");
            feedDot({150, 67});
            text({200, 80}, "radials", Qt::AlignLeft);
            text({150, 8}, long58 ? "5/8-wave vertical with base coil" : "Ground plane, radials sloping down");
            break;
        }
        case AntennaType::SlimJim:
            ground();
            line({150, 100}, {150, 88}, supportPen);
            line({140, 88}, {160, 88}, wirePen);
            line({140, 88}, {140, 16}, wirePen);
            line({140, 16}, {160, 16}, wirePen);
            line({160, 16}, {160, 60}, wirePen);
            line({160, 66}, {160, 88}, wirePen);
            line({140, 80}, {160, 80}, feedLinePen);
            feedDot({160, 80});
            text({168, 63}, "gap", Qt::AlignLeft);
            text({150, 6}, "Slim Jim: folded half-wave on a stub");
            break;
        }
        p.setFont(QFont("Segoe UI", 7));
        p.setPen(feed);
        if (gallery) {
            p.drawText(QPointF(8, 109), QString::fromUtf8("\xe2\x97\x8f feed point    dashed box: the feed the designer assumes"));
        } else {
            p.drawText(QPointF(236, 110), QString::fromUtf8("\xe2\x97\x8f feed point"));
        }
    }

private:
    AntennaType _type = AntennaType::Dipole;
};

QString Length(double metres) {
    const double totalInches = metres / 0.0254;
    if (metres < 1.0) return QString("%1 mm  (%2 in)").arg(metres * 1000.0, 0, 'f', 0).arg(totalInches, 0, 'f', 2);
    const int feet = static_cast<int>(totalInches / 12.0);
    return QString("%1 m  (%2 ft %3 in)").arg(metres, 0, 'f', 2).arg(feet).arg(totalInches - feet * 12.0, 0, 'f', 1);
}

struct DesignBand {
    const char* name;
    double mhz;
};
constexpr DesignBand kDesignBands[] = {{"160 m", 1.9}, {"80 m", 3.6}, {"60 m", 5.357}, {"40 m", 7.1}, {"30 m", 10.12}, {"20 m", 14.2},
                                 {"17 m", 18.1}, {"15 m", 21.2}, {"12 m", 24.94}, {"10 m", 28.5}, {"6 m", 50.2},
                                 {"4 m", 70.2}, {"2 m", 145.0}, {"70 cm", 433.0}};

struct Balun {
    const char* name;
    double ratio;
};
constexpr Balun kBaluns[] = {{"1:1 current balun", 1.0},     {"1:2 step-up (low-impedance beams)", 0.5}, {"1.5:1", 1.5},
                             {"2:1 balun", 2.0},              {"4:1 balun", 4.0},                         {"6:1 balun", 6.0},
                             {"9:1 unun", 9.0},               {"16:1 unun", 16.0},                        {"49:1 unun", 49.0},
                             {"64:1 unun", 64.0}};
} // namespace

AntennaDesignerWindow::AntennaDesignerWindow(MainWindow* mainWindow, QWidget* parent) : QMainWindow(parent), _mainWindow(mainWindow) {
    EnableWindowOptionsMenu(this, {true, {}, {}, true, {}, {}, [this](QMenu& menu) { if (_chart) static_cast<SwrCompareChart*>(_chart)->AddLookMenu(menu); }});   // right-click: this window's tick boxes and drop-downs, and the chart look
    setWindowTitle("Transmission One SDR Antenna Designer");
    MarkAsPanel(this);
    setStyleSheet(PanelStyleSheet());
    resize(820, 600);

    auto* central = new QWidget(this);
    auto* layout = new QHBoxLayout(central);

    auto* left = new QWidget(central);
    auto* form = new QFormLayout(left);
    _loading = true;
    QSettings settings;

    _typeCombo = new QComboBox(left);
    for (auto type : {AntennaType::Dipole, AntennaType::InvertedV, AntennaType::EndFedHalfWave, AntennaType::OffCentreFed,
                      AntennaType::QuarterWaveVertical, AntennaType::FullWaveLoop, AntennaType::DeltaLoop, AntennaType::Yagi2, AntennaType::Yagi3,
                      AntennaType::Moxon, AntennaType::Quad2, AntennaType::DeltaBeam2, AntennaType::JPole,
                      AntennaType::VerticalDipole, AntennaType::GroundPlane, AntennaType::FiveEighthWave, AntennaType::SlimJim}) {
        _typeCombo->addItem(hl2::antenna::TypeName(type), static_cast<int>(type));
    }
    _typeCombo->setCurrentIndex(std::max(0, _typeCombo->findData(settings.value("antennaDesigner/type", 0).toInt())));
    form->addRow("Antenna:", _typeCombo);

    _bandCombo = new QComboBox(left);
    _bandCombo->addItem("(set frequency below)", 0.0);
    _bandCombo->setToolTip("<qt>Sets the frequency to a usual point in a band, 160 m to 70 cm. 4 m, 2 m and 70 cm can be designed here, but the radio cannot sweep them: measure with a VHF/UHF analyzer.</qt>");
    for (const auto& b : kDesignBands) _bandCombo->addItem(b.name, b.mhz);
    form->addRow("Band:", _bandCombo);

    auto makeSpin = [&](double lo, double hi, double value, int decimals, const QString& suffix, const QString& key, const QString& /*tip: the tooltip catalogue supplies it*/) {
        auto* spin = new QDoubleSpinBox(left);
        spin->setRange(lo, hi);
        spin->setDecimals(decimals);
        spin->setSuffix(suffix);
        spin->setValue(settings.value("antennaDesigner/" + key, value).toDouble());
        return spin;
    };
    _freqSpin = makeSpin(0.5, 450.0, 7.1, 3, " MHz", "freq", "The frequency the antenna is to be resonant at (the middle of the part of the band you use).");
    form->addRow("Frequency:", _freqSpin);
    _heightSpin = makeSpin(0.5, 60.0, 10.0, 1, " m", "height", "Height above ground: the dipole or loop, the inverted-V apex, or the feed point of a vertical.");
    form->addRow("Height:", _heightSpin);
    _diameterSpin = makeSpin(0.2, 25.0, 2.0, 1, " mm", "diameter", "Diameter of the wire (or tube). Thicker is broader.");
    form->addRow("Wire diameter:", _diameterSpin);
    _velocitySpin = makeSpin(0.80, 1.00, 1.00, 2, "", "velocity", "1.00 for bare wire; about 0.97 for insulated wire, which makes the cut length shorter.");
    form->addRow("Wire factor:", _velocitySpin);
    _apexSpin = makeSpin(60.0, 180.0, 120.0, 0, " deg", "apex", "Inverted-V only: the angle between the two legs (180 is a flat dipole).");
    form->addRow("Apex angle:", _apexSpin);
    _groundCombo = new QComboBox(left);
    _groundCombo->addItem("Poor (dry, rocky)", static_cast<int>(GroundQuality::Poor));
    _groundCombo->addItem("Average", static_cast<int>(GroundQuality::Average));
    _groundCombo->addItem("Good (wet, salt water)", static_cast<int>(GroundQuality::Good));
    _groundCombo->setCurrentIndex(std::max(0, _groundCombo->findData(settings.value("antennaDesigner/ground", 1).toInt())));
    form->addRow("Ground:", _groundCombo);
    _systemSpin = makeSpin(25.0, 300.0, 50.0, 0, " ohm", "system", "What the feed line and the radio expect.");
    form->addRow("Feed line:", _systemSpin);
    _ratioSpin = makeSpin(0.0, 100.0, 0.0, 1, ":1", "ratio", "Impedance ratio of the matching transformer or balun; 0 uses the usual one for the chosen antenna.");
    _balunCombo = new QComboBox(left);
    _balunCombo->addItem("Usual for this antenna", 0.0);
    for (const auto& b : kBaluns) _balunCombo->addItem(b.name, b.ratio);
    form->addRow("Balun / transformer:", _balunCombo);
    form->addRow("Ratio:", _ratioSpin);

    auto* sweepButton = new QPushButton("Use analyzer sweep", left);
    connect(sweepButton, &QPushButton::clicked, this, [this] { UseAnalyzerSweep(); });
    auto* clearButton = new QPushButton("Clear sweep", left);
    connect(clearButton, &QPushButton::clicked, this, [this] {
        _measured.clear();
        Recompute();
    });
    auto* buttons = new QHBoxLayout();
    buttons->addWidget(sweepButton);
    buttons->addWidget(clearButton);
    form->addRow(buttons);
    layout->addWidget(left, 0);

    auto* right = new QWidget(central);
    auto* rightLayout = new QVBoxLayout(right);
    _illustration = new AntennaIllustration(right);
    rightLayout->addWidget(_illustration, 0);
    _results = new QTextEdit(right);
    _results->setReadOnly(true);
    _results->setMinimumHeight(190);
    rightLayout->addWidget(_results, 1);
    _chart = new SwrCompareChart(right);
    rightLayout->addWidget(_chart, 1);
    _trimLabel = new QLabel(right);
    _trimLabel->setWordWrap(true);
    rightLayout->addWidget(_trimLabel, 0);
    layout->addWidget(right, 1);
    setCentralWidget(central);

    auto onChange = [this] {
        if (_loading) return;
        SaveInputs();
        Recompute();
    };
    connect(_typeCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, onChange);
    connect(_groundCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, onChange);
    for (auto* spin : {_freqSpin, _heightSpin, _diameterSpin, _velocitySpin, _apexSpin, _systemSpin, _ratioSpin}) {
        connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, onChange);
    }
    // The balun list and the ratio box describe the same thing: picking a balun sets the ratio, and typing a ratio selects the matching balun.
    auto syncBalun = [this] {
        const QSignalBlocker block(_balunCombo);
        int index = 0;
        for (int i = 0; i < _balunCombo->count(); ++i) {
            if (std::abs(_balunCombo->itemData(i).toDouble() - _ratioSpin->value()) < 0.05) {
                index = i;
                break;
            }
        }
        _balunCombo->setCurrentIndex(index);
    };
    connect(_balunCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
        _ratioSpin->setValue(_balunCombo->itemData(index).toDouble());   // runs onChange
    });
    connect(_ratioSpin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, syncBalun);
    syncBalun();
    connect(_bandCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int index) {
        const double mhz = _bandCombo->itemData(index).toDouble();
        if (mhz > 0.0) _freqSpin->setValue(mhz);   // runs onChange
    });
    _loading = false;
    Recompute();

    if (settings.contains("antennaDesignerWindow/geometry")) restoreGeometry(settings.value("antennaDesignerWindow/geometry").toByteArray());
    KeepOnAScreen(this);
}

hl2::antenna::DesignInput AntennaDesignerWindow::ReadInput() const {
    hl2::antenna::DesignInput in;
    in.type = static_cast<AntennaType>(_typeCombo->currentData().toInt());
    in.frequencyMhz = _freqSpin->value();
    in.heightM = _heightSpin->value();
    in.wireDiameterMm = _diameterSpin->value();
    in.velocityFactor = _velocitySpin->value();
    in.apexAngleDeg = _apexSpin->value();
    in.ground = static_cast<GroundQuality>(_groundCombo->currentData().toInt());
    in.systemOhms = _systemSpin->value();
    in.transformerRatio = _ratioSpin->value();
    return in;
}

double AntennaDesignerWindow::DesignFrequencyMhz() const { return _freqSpin->value(); }

QString AntennaDesignerWindow::TrimAdviceFor(double targetMhz, double measuredMhz) const {
    hl2::antenna::DesignInput in = ReadInput();
    in.frequencyMhz = targetMhz;
    return QString("For a %1: %2").arg(QString(hl2::antenna::TypeName(in.type)).toLower(), QString::fromStdString(hl2::antenna::TrimAdvice(in, measuredMhz)));
}

std::vector<QPointF> AntennaDesignerWindow::PredictedCurve(double startMhz, double stopMhz, int points) const {
    std::vector<QPointF> out;
    for (const auto& p : hl2::antenna::PredictSwrCurve(ReadInput(), startMhz, stopMhz, points)) out.emplace_back(p.frequencyMhz, p.swr);
    return out;
}

void AntennaDesignerWindow::SaveInputs() const {
    QSettings s;
    s.setValue("antennaDesigner/type", _typeCombo->currentData().toInt());
    s.setValue("antennaDesigner/ground", _groundCombo->currentData().toInt());
    s.setValue("antennaDesigner/freq", _freqSpin->value());
    s.setValue("antennaDesigner/height", _heightSpin->value());
    s.setValue("antennaDesigner/diameter", _diameterSpin->value());
    s.setValue("antennaDesigner/velocity", _velocitySpin->value());
    s.setValue("antennaDesigner/apex", _apexSpin->value());
    s.setValue("antennaDesigner/system", _systemSpin->value());
    s.setValue("antennaDesigner/ratio", _ratioSpin->value());
}

void AntennaDesignerWindow::UseAnalyzerSweep() {
    _measured.clear();
    for (const QPointF& p : _mainWindow->AnalyzerSweepPoints()) _measured.push_back({p.x(), p.y()});
    Recompute();
    if (_measured.empty()) _trimLabel->setText("There is no sweep yet: run one in the Antenna Analyzer, then press this again.");   // after Recompute, which clears the label
}

void AntennaDesignerWindow::Recompute() {
    const hl2::antenna::DesignInput in = ReadInput();
    const bool invertedV = in.type == AntennaType::InvertedV;
    _apexSpin->setEnabled(invertedV);
    static_cast<AntennaIllustration*>(_illustration)->SetType(in.type);
    const hl2::antenna::Design d = hl2::antenna::ComputeDesign(in);

    QString html;
    html += QString("<b>%1 for %2 MHz</b><br>").arg(hl2::antenna::TypeName(in.type)).arg(in.frequencyMhz, 0, 'f', 3);
    switch (in.type) {
    case AntennaType::Dipole:
    case AntennaType::InvertedV:
        html += QString("Each leg: <b>%1</b><br>Total wire: %2<br>").arg(Length(d.legM), Length(d.totalWireM));
        break;
    case AntennaType::EndFedHalfWave:
        html += QString("Wire: <b>%1</b><br>").arg(Length(d.totalWireM));
        break;
    case AntennaType::OffCentreFed:
        html += QString("Short leg: <b>%1</b><br>Long leg: <b>%2</b><br>Total wire: %3<br>").arg(Length(d.legM), Length(d.legLongM), Length(d.totalWireM));
        break;
    case AntennaType::QuarterWaveVertical:
        html += QString("Radiator: <b>%1</b><br>Each radial: about %2<br>").arg(Length(d.legM), Length(d.legM * 1.02));
        break;
    case AntennaType::FullWaveLoop:
        html += QString("Perimeter: <b>%1</b><br>Each side of a square: %2<br>").arg(Length(d.totalWireM), Length(d.loopSideM));
        break;
    case AntennaType::DeltaLoop:
        html += QString("Perimeter: <b>%1</b><br>").arg(Length(d.totalWireM));
        break;
    case AntennaType::Yagi2:
    case AntennaType::Yagi3:
    case AntennaType::Moxon:
    case AntennaType::Quad2:
    case AntennaType::DeltaBeam2:
    case AntennaType::JPole:
    case AntennaType::SlimJim:
        html += QString("Total wire: %1<br>").arg(Length(d.totalWireM));
        break;
    case AntennaType::VerticalDipole:
        html += QString("Each half: <b>%1</b><br>Total length: %2<br>").arg(Length(d.legM), Length(d.totalWireM));
        break;
    case AntennaType::GroundPlane:
    case AntennaType::FiveEighthWave:
        html += QString("Upright: <b>%1</b><br>").arg(Length(d.legM));
        break;
    }
    for (const auto& dim : d.dimensions) html += QString("%1: <b>%2</b><br>").arg(QString::fromStdString(dim.label).toHtmlEscaped(), Length(dim.metres));
    if (d.gainDbi > 0.0) {
        html += QString("Approximate gain: %1 dBi in free space").arg(d.gainDbi, 0, 'f', 1);
        if (d.frontToBackDb > 0.0) html += QString(", front-to-back about %1 dB").arg(d.frontToBackDb, 0, 'f', 0);
        html += "<br>";
    }
    html += QString("Estimated feed resistance: %1 ohm, through %2:1 -> about %3 ohm<br>")
                .arg(d.feedResistanceOhms, 0, 'f', 0).arg(d.transformerRatio, 0, 'g', 3).arg(d.feedResistanceOhms / d.transformerRatio, 0, 'f', 0);
    html += QString("Predicted SWR at the design frequency: <b>%1:1</b>; 2:1 bandwidth about <b>%2 kHz</b> (Q %3)<br><br>")
                .arg(d.swrAtDesign, 0, 'f', 2).arg(d.bandwidth2to1Khz, 0, 'f', 0).arg(d.qFactor, 0, 'f', 1);
    html += QString::fromStdString(d.notes).toHtmlEscaped();
    html += "<br><br><i>These are planning estimates: cut the wire a little long and trim it while watching the analyzer sweep.</i>";
    html += "<br><br><b>Other bands</b><table cellpadding='3'>";
    for (const auto use : {hl2::antenna::BandUse::Works, hl2::antenna::BandUse::Close, hl2::antenna::BandUse::Addition}) {
        const char* verdict = use == hl2::antenna::BandUse::Works ? "Works" : use == hl2::antenna::BandUse::Close ? "Nearly" : "Needs adding";
        for (const auto& other : hl2::antenna::OtherBands(in)) {
            if (other.use != use) continue;
            html += QString("<tr><td><b>%1</b></td><td>%2</td><td>%3</td></tr>").arg(QString::fromStdString(other.band), verdict, QString::fromStdString(other.how).toHtmlEscaped());
        }
    }
    html += "</table><i>Other bands are estimates from the wire's length: sweep each one with the analyzer before you transmit on it.</i>";
    _results->setHtml(html);

    const double span = in.frequencyMhz * 0.10;
    const double start = in.frequencyMhz - span;
    const double stop = in.frequencyMhz + span;
    static_cast<SwrCompareChart*>(_chart)->SetData(hl2::antenna::PredictSwrCurve(in, start, stop, 201), _measured, start, stop, in.frequencyMhz);
    _trimLabel->setText(_measured.empty() ? QString() : QString::fromStdString(hl2::antenna::TrimAdvice(in, hl2::antenna::MeasuredResonanceMhz(_measured))));
}

// While this window is open every HUD is off (re-checked once the show / hide has finished, when isVisible is settled).
void AntennaDesignerWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    _mainWindow->QueueHudSuspensionUpdate();
}

void AntennaDesignerWindow::hideEvent(QHideEvent* event) {
    QMainWindow::hideEvent(event);
    _mainWindow->QueueHudSuspensionUpdate();
}

void AntennaDesignerWindow::closeEvent(QCloseEvent* event) {
    QSettings().setValue("antennaDesignerWindow/geometry", saveGeometry());
    event->ignore();
    hide();
}

} // namespace hl2::gui
