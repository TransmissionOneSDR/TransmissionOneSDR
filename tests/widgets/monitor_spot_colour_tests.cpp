// The CPU and network monitor at narrow widths, and the operator's own spot colours.
#include <QApplication>
#include <QImage>
#include <QPainter>
#include <QSettings>
#include <catch2/catch_test_macros.hpp>

#include "dx_board.hpp"
#include "system_monitor_window.hpp"

using namespace hl2::gui;

namespace {
void Prepare() {
    static int argc = 1;
    static char name[] = "hl2_widget_tests";
    static char* argv[] = {name};
    if (!QApplication::instance()) new QApplication(argc, argv);
    QCoreApplication::setOrganizationName("hl2-monitor-colour-test");
    QCoreApplication::setApplicationName("hl2-monitor-colour-test");
    QSettings().clear();
}
bool Has(const QImage& image, const QColor& colour) {
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            if (image.pixelColor(x, y).rgb() == colour.rgb()) return true;
    return false;
}
} // namespace

TEST_CASE("The system monitor can be narrow, and shows only the chosen parts", "[monitor]") {
    Prepare();
    SetSystemMonitorRadioSource([] { return RadioTraffic{true, 1000, 3}; });
    SystemMonitorWindow window;
    window.resize(150, 420);
    window.show();
    QApplication::processEvents();
    CHECK(window.width() <= 160);
    const int all = window.View()->PreferredHeight();
    const QByteArray shot = qgetenv("HL2_TEST_SHOTS");
    if (!shot.isEmpty()) window.grab().save(QString::fromLocal8Bit(shot) + "/monitor.png");

    QSettings().setValue("systemMonitor/graphs", false);
    QSettings().setValue("systemMonitor/network", false);
    SystemMonitorView plain;
    CHECK(plain.PreferredHeight() < all);
    QSettings().setValue("systemMonitor/cpu", false);
    QSettings().setValue("systemMonitor/radio", false);
    SystemMonitorView none;
    CHECK(none.PreferredHeight() > 20);   // never an empty box
    QSettings().clear();
}

TEST_CASE("Spot colours can be chosen and put back", "[dxcolours]") {
    Prepare();
    DxData data;
    data.band = "20m";
    data.spots.push_back({"VK1ABC", 14200.0, "SSB", "Australia", 1, /*newCountry=*/true, false, false});
    const auto draw = [&data] {
        QImage image(420, 120, QImage::Format_ARGB32);
        image.fill(Qt::black);
        QPainter painter(&image);
        PaintDxBoard(painter, image.size(), DxLook::Highlighted, data, 0, 0);
        painter.end();
        return image;
    };
    const QColor mine(255, 0, 255);
    CHECK_FALSE(DxColourChosen(DxColour::NewCountry));
    CHECK_FALSE(Has(draw(), mine));
    SetDxColour(DxColour::NewCountry, mine);
    CHECK(SavedDxColour(DxColour::NewCountry) == mine);
    CHECK(Has(draw(), mine));   // the bar at the start of the row
    SetDxColour(DxColour::NewCountry, QColor());
    CHECK_FALSE(DxColourChosen(DxColour::NewCountry));
    CHECK_FALSE(Has(draw(), mine));
    QSettings().clear();
}
