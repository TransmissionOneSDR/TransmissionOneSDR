// The cross-needle meter's chosen range and colours, in its window and on a HUD.
#include <QApplication>
#include <QImage>
#include <QPixmap>
#include <QSettings>
#include <catch2/catch_test_macros.hpp>

#include "cross_needle_meter.hpp"

using namespace hl2::gui;

namespace {
bool Has(const QImage& image, const QColor& colour) {
    for (int y = 0; y < image.height(); ++y)
        for (int x = 0; x < image.width(); ++x)
            if (image.pixelColor(x, y).rgb() == colour.rgb()) return true;
    return false;
}
} // namespace

TEST_CASE("The cross-needle meter takes a chosen range and colours, the window and HUD apart", "[crossneedle]") {
    static int argc = 1;
    static char name[] = "hl2_widget_tests";
    static char* argv[] = {name};
    if (!QApplication::instance()) new QApplication(argc, argv);
    QCoreApplication::setOrganizationName("hl2-cross-needle-test");
    QCoreApplication::setApplicationName("hl2-cross-needle-test");
    QSettings().clear();

    CrossNeedleMeter window;
    CrossNeedleMeter hud(nullptr, /*hud=*/true);
    hud.resize(360, 295);
    window.SetReading(5.0, 1.5);
    CHECK(window.Range() == 20.0);
    QSettings().setValue("crossNeedle/range", 200);
    window.LoadLook();   // the options are kept in memory: read them again after changing them from outside
    window.SetReading(5.0, 1.5);
    CHECK(window.Range() == 200.0);
    QSettings().setValue("crossNeedle/range", 0);
    window.LoadLook();

    const QColor mine(255, 0, 255);
    CHECK_FALSE(Has(window.grab().toImage(), mine));
    window.SetColour(CrossNeedleMeter::Colour::ForwardNeedle, mine);
    CHECK(Has(window.grab().toImage(), mine));
    CHECK(hud.ColourNow(CrossNeedleMeter::Colour::ForwardNeedle) != mine);   // the HUD keeps its own
    window.SetColour(CrossNeedleMeter::Colour::ForwardNeedle, {});
    CHECK_FALSE(Has(window.grab().toImage(), mine));

    const QByteArray shot = qgetenv("HL2_TEST_SHOTS");
    if (!shot.isEmpty()) {
        const QString folder = QString::fromLocal8Bit(shot);
        window.SetReading(8.0, 2.0);
        window.grab().save(folder + "/needle_window.png");
        hud.SetReading(8.0, 2.0);
        QPixmap over(hud.size());
        over.fill(QColor(12, 22, 36));
        hud.render(&over, QPoint(), QRegion(), QWidget::DrawChildren);
        over.save(folder + "/needle_hud.png");
    }
    QSettings().clear();
}
