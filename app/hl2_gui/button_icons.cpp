#include "button_icons.hpp"

#include <QEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPixmap>
#include <QByteArray>
#include <QSettings>
#include <QSvgRenderer>
#include <algorithm>
#include <cmath>

namespace hl2::gui {

namespace {

bool Draw(QPainter& p, const QString& name) {
    if (name == "plug" || name == "plug-off") {
        p.drawRoundedRect(QRectF(18, 24, 28, 17), 4, 4);
        p.drawLine(QPointF(26, 12), QPointF(26, 24));
        p.drawLine(QPointF(38, 12), QPointF(38, 24));
        p.drawLine(QPointF(32, 41), QPointF(32, 55));
        if (name == "plug-off") p.drawLine(QPointF(10, 8), QPointF(54, 56));
    } else if (name == "mic") {
        p.drawRoundedRect(QRectF(24, 6, 16, 28), 8, 8);
        QPainterPath arc;
        arc.moveTo(16, 28);
        arc.arcTo(QRectF(16, 14, 32, 28), 180, 180);
        p.drawPath(arc);
        p.drawLine(QPointF(32, 42), QPointF(32, 54));
        p.drawLine(QPointF(22, 54), QPointF(42, 54));
    } else if (name == "antenna") {
        p.drawLine(QPointF(32, 28), QPointF(32, 57));
        p.drawLine(QPointF(32, 28), QPointF(21, 57));
        p.drawLine(QPointF(32, 28), QPointF(43, 57));
        p.drawLine(QPointF(25, 46), QPointF(39, 46));
        for (const double r : {9.0, 18.0}) {
            QPainterPath wave;
            wave.arcMoveTo(QRectF(32 - r, 22 - r, 2 * r, 2 * r), 40);
            wave.arcTo(QRectF(32 - r, 22 - r, 2 * r, 2 * r), 40, 100);
            p.drawPath(wave);
        }
        p.setBrush(p.pen().color());
        p.drawEllipse(QPointF(32, 22), 2.5, 2.5);
    } else if (name == "two-tone") {   // two tones added together: the test signal's own waveform
        QPainterPath wave;
        for (int x = 6; x <= 58; ++x) {
            const double t = (x - 6) * 0.30;
            const double y = 32.0 - 9.0 * (std::sin(t) + 0.75 * std::sin(t * 1.7));
            if (x == 6) wave.moveTo(x, y);
            else wave.lineTo(x, y);
        }
        p.drawPath(wave);
    } else {
        return false;
    }
    return true;
}

// The imported Lucide icons (https://github.com/lucide-icons/lucide, ISC licence, licenses/lucide-ISC.txt): 24 x 24, stroke-only. %COLOUR% is replaced by the colour wanted.
QByteArray LucideSvg(const QString& name) {
    const char* body = nullptr;
    if (name == "plug") {
        body = R"(<path d="M12 22v-5"/><path d="M15 8V2"/><path d="M17 8a1 1 0 0 1 1 1v4a4 4 0 0 1-4 4h-4a4 4 0 0 1-4-4V9a1 1 0 0 1 1-1z"/><path d="M9 8V2"/>)";
    } else if (name == "plug-off") {   // Lucide's "unplug"
        body = R"(<path d="m19 5 3-3"/><path d="m2 22 3-3"/><path d="M6.3 20.3a2.4 2.4 0 0 0 3.4 0L12 18l-6-6-2.3 2.3a2.4 2.4 0 0 0 0 3.4Z"/><path d="M7.5 13.5 10 11"/><path d="M10.5 16.5 13 14"/><path d="m12 6 6 6 2.3-2.3a2.4 2.4 0 0 0 0-3.4l-2.6-2.6a2.4 2.4 0 0 0-3.4 0Z"/>)";
    } else if (name == "mic") {
        body = R"(<path d="M12 19v3"/><path d="M19 10v2a7 7 0 0 1-14 0v-2"/><rect x="9" y="2" width="6" height="13" rx="3"/>)";
    } else if (name == "antenna") {   // Lucide's "radio-tower"
        body = R"(<path d="M4.9 16.1C1 12.2 1 5.8 4.9 1.9"/><path d="M7.8 4.7a6.14 6.14 0 0 0-.8 7.5"/><circle cx="12" cy="9" r="2"/><path d="M16.2 4.8c2 2 2.26 5.11.8 7.47"/><path d="M19.1 1.9a9.96 9.96 0 0 1 0 14.1"/><path d="M9.5 18h5"/><path d="m8 22 4-11 4 11"/>)";
    } else if (name == "two-tone") {   // Lucide's "audio-waveform"
        body = R"(<path d="M2 13a2 2 0 0 0 2-2V7a2 2 0 0 1 4 0v13a2 2 0 0 0 4 0V4a2 2 0 0 1 4 0v13a2 2 0 0 0 4 0v-4a2 2 0 0 1 2-2"/>)";
    }
    if (!body) return {};
    return QByteArray(R"(<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24" viewBox="0 0 24 24" fill="none" stroke="%COLOUR%" stroke-width="2" stroke-linecap="round" stroke-linejoin="round">)") + body + "</svg>";
}

// The icon's own colour when "coloured icons" is on; the button's text colour otherwise.
QColor OwnColour(const QString& name) {
    if (name == "plug") return QColor(46, 184, 92);        // Connect: green
    if (name == "plug-off") return QColor(224, 96, 80);    // Disconnect: a muted red
    if (name == "mic") return QColor(235, 64, 52);         // PTT: red
    if (name == "antenna") return QColor(255, 176, 0);     // TUNE: amber
    if (name == "two-tone") return QColor(64, 156, 255);   // 2-Tone: blue
    return QColor();
}

QPixmap RenderLucide(const QString& name, const QColor& colour) {
    constexpr int kSize = 96;
    QByteArray svg = LucideSvg(name);
    svg.replace("%COLOUR%", colour.name().toUtf8());
    QPixmap pixmap(kSize, kSize);
    pixmap.fill(Qt::transparent);
    QSvgRenderer renderer(svg);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);
    renderer.render(&p, QRectF(0, 0, kSize, kSize));
    return pixmap;
}

QPixmap Render(const QString& name, const QColor& colour) {
    constexpr int kSize = 96;
    QPixmap pixmap(kSize, kSize);
    pixmap.fill(Qt::transparent);
    QPainter p(&pixmap);
    p.setRenderHint(QPainter::Antialiasing);
    p.scale(kSize / 64.0, kSize / 64.0);
    p.setPen(QPen(colour, 5.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    Draw(p, name);
    return pixmap;
}

// The program's colours come from a style sheet, and a button's palette only has them once the button has been polished (and again if the theme changes): the icon is drawn again whenever
// the palette or the style changes, so it is never a dark picture on a dark button.
class IconRefresher : public QObject {
public:
    explicit IconRefresher(QAbstractButton* button) : QObject(button), _button(button) { button->installEventFilter(this); }
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (watched == _button && (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange) && !_busy) {
            const QString name = _button->property("hl2ButtonIcon").toString();
            if (!name.isEmpty()) {
                _busy = true;
                _button->setIcon(ButtonIcon(name, _button->palette()));
                _busy = false;
            }
        }
        return false;
    }

private:
    QAbstractButton* _button;
    bool _busy = false;
};

bool Known(const QString& name) {
    QPixmap probe(8, 8);
    QPainter p(&probe);
    return Draw(p, name);
}

}  // namespace

QIcon ButtonIcon(const QString& name, const QPalette& palette, IconPack pack, bool coloured) {
    QIcon icon;
    if (!Known(name)) return icon;
    QColor normal = palette.color(QPalette::Active, QPalette::ButtonText);
    const QColor disabled = palette.color(QPalette::Disabled, QPalette::ButtonText);
    if (coloured && OwnColour(name).isValid()) normal = OwnColour(name);
    const auto render = [&](const QColor& colour) { return pack == IconPack::Lucide ? RenderLucide(name, colour) : Render(name, colour); };
    icon.addPixmap(render(normal), QIcon::Normal);
    icon.addPixmap(render(disabled), QIcon::Disabled);   // (a disabled button stays grey, coloured or not)
    return icon;
}

QIcon ButtonIcon(const QString& name, const QPalette& palette) { return ButtonIcon(name, palette, ButtonIconPack(), ButtonIconsColoured()); }

void StyleButton(QAbstractButton* button, const QString& iconName, const QString& fullText, const QString& shortText, int style) {
    if (!button) return;
    if (button->toolTip().isEmpty() && style == 1) button->setToolTip(fullText);
    if (style == 0) {
        button->setProperty("hl2ButtonIcon", QVariant());
        button->setIcon(QIcon());
        button->setText(fullText);
        button->setMinimumWidth(0);
        if (button->property("hl2ButtonAccName").toBool()) {   // the name made for an icon-only button goes again
            button->setAccessibleName(QString());
            button->setProperty("hl2ButtonAccName", QVariant());
        }
        return;
    }
    if (!button->property("hl2ButtonRefresher").toBool()) {   // (once per button)
        new IconRefresher(button);
        button->setProperty("hl2ButtonRefresher", true);
    }
    button->ensurePolished();   // (the style sheet's colours are in the palette from here on)
    button->setProperty("hl2ButtonIcon", iconName);
    button->setIcon(ButtonIcon(iconName, button->palette()));
    button->setIconSize(QSize(20, 20));
    button->setText(style == 1 ? QString() : shortText);
    button->setMinimumWidth(style == 1 ? 40 : 0);
    // A screen reader names a button from its text: an icon-only button gets its words as its accessible name.
    if (style == 1) {
        button->setAccessibleName(fullText);
        button->setProperty("hl2ButtonAccName", true);
    } else if (button->property("hl2ButtonAccName").toBool()) {
        button->setAccessibleName(QString());
        button->setProperty("hl2ButtonAccName", QVariant());
    }
}

int ButtonStyle() { return std::clamp(QSettings().value("gui/buttonStyle", 0).toInt(), 0, 2); }
void SetButtonStyle(int style) { QSettings().setValue("gui/buttonStyle", std::clamp(style, 0, 2)); }

IconPack ButtonIconPack() { return QSettings().value("gui/buttonIconPack", 0).toInt() == 1 ? IconPack::Lucide : IconPack::Drawn; }
void SetButtonIconPack(IconPack pack) { QSettings().setValue("gui/buttonIconPack", static_cast<int>(pack)); }
bool ButtonIconsColoured() { return QSettings().value("gui/buttonIconsColoured", false).toBool(); }
void SetButtonIconsColoured(bool coloured) { QSettings().setValue("gui/buttonIconsColoured", coloured); }

}  // namespace hl2::gui
