// The lamps beside the frequency readout that show which automatic modes are on (4 December 2026).
#include <QApplication>
#include <QImage>
#include <QPainter>
#include <catch2/catch_test_macros.hpp>

#include "auto_mode_badges.hpp"

using namespace hl2::gui;

namespace {
void EnsureApp() {
    if (!QCoreApplication::instance()) {
        static int argc = 1;
        static char arg0[] = "hl2_widget_tests";
        static char* argv[] = {arg0, nullptr};
        static QApplication app(argc, argv);
    }
}
}  // namespace

TEST_CASE("Auto mode badges sit left of the readout and flash when something changes", "[autobadges]") {
    EnsureApp();
    QWidget host;
    host.resize(900, 120);
    AutoModeBadges badges(&host);
    CHECK(badges.testAttribute(Qt::WA_TransparentForMouseEvents));

    std::vector<AutoModeBadge> on{{"fit", "AUTO FIT", "", true}, {"whistle", "WHISTLE", "0", true}};
    badges.Show(on, 400, 40, 4, 1000);
    CHECK_FALSE(badges.isHidden());
    CHECK(badges.geometry().right() < 400);
    CHECK(badges.geometry().left() >= 4);
    CHECK(badges.Lit("fit", 1000));
    CHECK_FALSE(badges.Lit("fit", 1000 + AutoModeBadges::kBlinkMs));
    CHECK(badges.Lit("fit", 1000 + 2 * AutoModeBadges::kBlinkMs));
    CHECK_FALSE(badges.Lit("fit", 1000 + AutoModeBadges::kFlashMs));

    // the same again does not flash; a change does, for that badge only
    on[1] = {"whistle", "WHISTLE 1", "1", true};
    badges.Show(on, 400, 40, 4, 9000);
    CHECK_FALSE(badges.Lit("fit", 9000));
    CHECK(badges.Lit("whistle", 9000));

    // no room to the left: kept on the spectrum
    badges.Show(on, 30, 40, 4, 9500);
    CHECK(badges.geometry().left() == 4);

    // too narrow for two columns: all in one
    std::vector<AutoModeBadge> four{{"a", "AUTO FIT", "", true}, {"b", "WHISTLE", "", true}, {"c", "AUTO SQL", "", true}, {"d", "AUTO NR", "", true}};
    badges.Show(four, 600, 60, 4, 9600);
    const QSize wide = badges.size();
    badges.Show(four, 140, 60, 4, 9700);
    CHECK(badges.width() < wide.width());
    CHECK(badges.height() > wide.height());

    // switched off and on again flashes again
    badges.Show({}, 400, 40, 4, 20000);
    CHECK(badges.isHidden());
    badges.Show(on, 400, 40, 4, 30000);
    CHECK(badges.Lit("fit", 30000));

    // nothing painted behind them: the spectrum shows through, as it does around the frequency digits
    badges.Show(on, 400, 40, 4, 30000 + AutoModeBadges::kFlashMs);
    QImage clear(badges.size(), QImage::Format_ARGB32);
    clear.fill(Qt::transparent);
    badges.render(&clear, QPoint(), QRegion(), QWidget::DrawChildren);
    CHECK(qAlpha(clear.pixel(5, 6)) == 0);
    int solid = 0;
    for (int y = 0; y < clear.height(); ++y)
        for (int x = 0; x < clear.width(); ++x) solid += qAlpha(clear.pixel(x, y)) == 255 ? 1 : 0;
    CHECK(solid > 50);

    // a picture to look at, if asked for
    if (const QByteArray to = qgetenv("HL2_BADGE_PICTURE"); !to.isEmpty()) {
        std::vector<AutoModeBadge> all{{"fit", "AUTO FIT + DODGE", "d", true}, {"whistle", "WHISTLE 2", "2", true},
                                       {"squelch", QString::fromUtf8("AUTO SQL -104 dB"), "set", true}, {"nr", "AUTO NR OFF", "off", false}};
        badges.Show(all, 480, 50, 4, 50000);
        badges.Show(all, 480, 50, 4, 50000 + AutoModeBadges::kFlashMs);
        QImage picture(900, 120, QImage::Format_ARGB32);
        picture.fill(QColor(10, 18, 32));
        badges.render(&picture, badges.pos(), QRegion(), QWidget::DrawChildren);
        QPainter painter(&picture);
        QFont big = painter.font();
        big.setPixelSize(44);
        painter.setFont(big);
        painter.setPen(Qt::white);
        painter.drawText(QRect(490, 20, 360, 60), Qt::AlignVCenter, "14.205.000");
        painter.end();
        CHECK(picture.save(QString::fromLocal8Bit(to)));
    }
}
