// Button icons (2026-11-22): the top-bar buttons as text, icon tiles or an icon with a label.
#include <QApplication>
#include <QElapsedTimer>
#include <QImage>
#include <QMap>
#include <QPushButton>
#include <QSettings>
#include <catch2/catch_test_macros.hpp>

#include "button_icons.hpp"

using namespace hl2::gui;

namespace {
void EnsureApp() {
    if (!QCoreApplication::instance()) {
        static int argc = 1;
        static char arg0[] = "hl2_widget_tests";
        static char* argv[] = {arg0, nullptr};
        static QApplication app(argc, argv);
    }
    QCoreApplication::setOrganizationName("hl2-button-icons-test");   // (QSettings needs a name, and another test may have made the application without one)
    QCoreApplication::setApplicationName("hl2-button-icons-test");
}
}  // namespace

TEST_CASE("button icons: every icon the top bar uses draws, an unknown name gives none", "[icons]") {
    EnsureApp();
    QPushButton button;
    for (const char* name : {"plug", "plug-off", "mic", "antenna", "two-tone"}) {
        const QIcon icon = ButtonIcon(name, button.palette());
        INFO(name);
        CHECK_FALSE(icon.isNull());
        CHECK_FALSE(icon.pixmap(20, 20).toImage().isNull());
    }
    CHECK(ButtonIcon("no-such-icon", button.palette()).isNull());
}

TEST_CASE("button icons: text only, icon tiles and icon with label", "[icons]") {
    EnsureApp();
    QPushButton button;
    StyleButton(&button, "mic", "PTT (hold)", "PTT", 0);
    CHECK(button.text() == "PTT (hold)");
    CHECK(button.icon().isNull());
    StyleButton(&button, "mic", "PTT (hold)", "PTT", 1);
    CHECK(button.text().isEmpty());
    CHECK_FALSE(button.icon().isNull());
    CHECK(button.toolTip() == "PTT (hold)");   // the words are not lost: they become the tooltip
    StyleButton(&button, "mic", "PTT (hold)", "PTT", 2);
    CHECK(button.text() == "PTT");
    CHECK_FALSE(button.icon().isNull());
    StyleButton(&button, "mic", "PTT (hold)", "PTT", 0);   // and back
    CHECK(button.text() == "PTT (hold)");
    CHECK(button.icon().isNull());
}

TEST_CASE("button icons: the chosen style is saved and kept between 0 and 2", "[icons]") {
    EnsureApp();
    QSettings().remove("gui/buttonStyle");
    CHECK(ButtonStyle() == 0);   // text only until it is changed
    SetButtonStyle(2);
    CHECK(ButtonStyle() == 2);
    SetButtonStyle(9);
    CHECK(ButtonStyle() == 2);
    SetButtonStyle(-4);
    CHECK(ButtonStyle() == 0);
    QSettings().remove("gui/buttonStyle");
}

TEST_CASE("button icons: an icon-only button keeps a screen-reader name, and the icon takes the style sheet's colour", "[icons]") {
    EnsureApp();
    QPushButton button;
    button.setStyleSheet("QPushButton { color: #ff2020; background: #101010; }");
    StyleButton(&button, "mic", "PTT (hold)", "PTT", 1);   // (before the button has been shown: the colour is only known once it is polished)
    CHECK(button.accessibleName() == "PTT (hold)");
    button.show();
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 200) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    const QImage image = button.icon().pixmap(20, 20).toImage();
    int red = 0, other = 0;
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x) {
            const QColor c = image.pixelColor(x, y);
            if (c.alpha() > 200) (c.red() > 200 && c.green() < 90 && c.blue() < 90 ? red : other)++;
        }
    INFO("red pixels " << red << ", other " << other);
    CHECK(red > 20);
    CHECK(other == 0);   // no dark-on-dark icon
    StyleButton(&button, "mic", "PTT (hold)", "PTT", 2);
    CHECK(button.accessibleName().isEmpty());   // a button with its own text needs no extra name
}

TEST_CASE("button icons: the Lucide pack and coloured icons", "[icons]") {
    EnsureApp();
    QPushButton button;
    const auto commonColour = [](const QIcon& icon) {   // the most common fully opaque colour in the picture
        const QImage image = icon.pixmap(40, 40).toImage().convertToFormat(QImage::Format_ARGB32);
        QMap<QRgb, int> counts;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                if (qAlpha(image.pixel(x, y)) == 255) ++counts[image.pixel(x, y)];
        QRgb best = 0;
        int bestCount = 0;
        for (auto it = counts.begin(); it != counts.end(); ++it)
            if (it.value() > bestCount) { best = it.key(); bestCount = it.value(); }
        return QColor(best);
    };
    for (const char* name : {"plug", "plug-off", "mic", "antenna", "two-tone"}) {
        INFO(name);
        const QIcon lucide = ButtonIcon(name, button.palette(), IconPack::Lucide, false);
        REQUIRE_FALSE(lucide.isNull());
        const QImage drawn = ButtonIcon(name, button.palette(), IconPack::Drawn, false).pixmap(40, 40).toImage();
        CHECK(lucide.pixmap(40, 40).toImage() != drawn);   // different artwork
    }
    CHECK(ButtonIcon("no-such-icon", button.palette(), IconPack::Lucide, true).isNull());
    for (const IconPack pack : {IconPack::Drawn, IconPack::Lucide}) {   // coloured: red PTT, amber TUNE, green Connect; plain: the button's text colour
        const QColor mic = commonColour(ButtonIcon("mic", button.palette(), pack, true));
        const QColor antenna = commonColour(ButtonIcon("antenna", button.palette(), pack, true));
        const QColor plug = commonColour(ButtonIcon("plug", button.palette(), pack, true));
        CHECK(mic.red() > 200);
        CHECK(mic.green() < 100);
        CHECK(antenna.red() > 200);
        CHECK(antenna.green() > 140);
        CHECK(antenna.blue() < 60);
        CHECK(plug.green() > 150);
        CHECK(plug.red() < 90);
        const QColor plain = commonColour(ButtonIcon("mic", button.palette(), pack, false));
        CHECK(plain.rgb() == button.palette().color(QPalette::Active, QPalette::ButtonText).rgb());
    }
}

TEST_CASE("button icons: the pack and colour choices are saved", "[icons]") {
    EnsureApp();
    QSettings().remove("gui/buttonIconPack");
    QSettings().remove("gui/buttonIconsColoured");
    CHECK(ButtonIconPack() == IconPack::Drawn);   // today's look until changed
    CHECK_FALSE(ButtonIconsColoured());
    SetButtonIconPack(IconPack::Lucide);
    SetButtonIconsColoured(true);
    CHECK(ButtonIconPack() == IconPack::Lucide);
    CHECK(ButtonIconsColoured());
    QSettings().remove("gui/buttonIconPack");
    QSettings().remove("gui/buttonIconsColoured");
}
