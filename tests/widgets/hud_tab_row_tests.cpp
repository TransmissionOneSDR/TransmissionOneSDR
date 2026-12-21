// The live map HUD's titles (2026-12-01): with large HUD text on a narrower HUD, every title must fit inside its own tab.
#include <QApplication>
#include <QPainter>
#include <QPushButton>
#include <catch2/catch_test_macros.hpp>

#include "hud_tab_row.hpp"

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

const QStringList kTitles{"Street", "Satellite", "Topo", "Space", "Prop", "Globe", "Full screen"};
}  // namespace

TEST_CASE("HUD map titles shrink together so each fits its tab", "[hudtabs]") {
    EnsureApp();
    HudTabRow row;
    std::vector<QPushButton*> buttons;
    std::vector<double> points(kTitles.size(), 0.0);
    for (int i = 0; i < kTitles.size(); ++i) {
        auto* button = new QPushButton(kTitles[i]);
        row.Add(button, [&points, i](double p) { points[i] = p; });
        buttons.push_back(button);
    }
    QFont font("Segoe UI");
    font.setPointSizeF(32.0);   // large HUD text
    row.SetTabFont(font);

    for (const int width : {2000, 843, 500}) {
        INFO("row width " << width);
        row.resize(width, row.sizeHint().height());
        row.show();
        QCoreApplication::processEvents();
        QFont drawn = font;
        drawn.setPointSizeF(points.front());
        int previousRight = -1;
        for (int i = 0; i < kTitles.size(); ++i) {
            INFO(kTitles[i].toStdString());
            CHECK(points[i] == points.front());
            CHECK(QFontMetrics(drawn).horizontalAdvance(kTitles[i]) + 10 <= buttons[i]->width());
            CHECK(buttons[i]->x() > previousRight);
            CHECK(buttons[i]->geometry().right() < width);
            previousRight = buttons[i]->geometry().right();
        }
        if (width >= row.sizeHint().width()) CHECK(points.front() == 32.0);   // room enough: the HUD's own size
        else CHECK(points.front() < 32.0);
    }
    CHECK(row.minimumSizeHint().width() < 200);   // the row never forces the HUD wider

    // A hidden tab leaves no gap and gives its room to the others.
    row.resize(500, row.height());
    QCoreApplication::processEvents();
    const double before = points.front();
    buttons.back()->hide();
    QCoreApplication::processEvents();
    CHECK(points.front() > before);
}
