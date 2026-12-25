#include <QApplication>
#include <QWidget>
#include <catch2/catch_test_macros.hpp>

#include "front_guard.hpp"

TEST_CASE("An on-top window lying over a window in use is put out of the way, then given back", "[frontguard]") {
    static int argc = 1;
    static char name[] = "t";
    static char* argv[] = {name, nullptr};
    if (!QApplication::instance()) new QApplication(argc, argv);

    QWidget main, settings;
    QWidget hud(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    QWidget aside(nullptr, Qt::Tool | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    QWidget map(&settings, Qt::Tool | Qt::FramelessWindowHint);   // part of the window in use
    settings.setGeometry(100, 100, 300, 200);
    map.setGeometry(120, 120, 80, 40);
    hud.setGeometry(150, 150, 100, 60);
    aside.setGeometry(600, 100, 100, 60);
    settings.show();
    hud.show();
    aside.show();
    map.show();
    hud.setWindowOpacity(0.8);
    QApplication::processEvents();

    hl2::gui::FrontGuard guard(&main);
    guard.Sweep({&settings});
    CHECK(hud.windowOpacity() == 0.0);
    CHECK(aside.windowOpacity() == 1.0);   // not in the way
    CHECK(settings.windowOpacity() == 1.0);
    CHECK(map.windowOpacity() == 1.0);

    guard.Sweep({});
    CHECK(hud.windowOpacity() > 0.75);
    CHECK(hud.windowOpacity() < 0.85);
}
