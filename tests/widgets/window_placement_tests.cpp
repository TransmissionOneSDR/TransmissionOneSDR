// Window placement (2026-11-22): a window stays where it was while it is reachable on ANY connected screen, is moved onto the primary screen only when no screen shows it, and a window with
// no memory of its own is restored from the geometry saved when it was hidden.
#include <cstdlib>

#include <QApplication>
#include <QDockWidget>
#include <QGuiApplication>
#include <QMainWindow>
#include <QScreen>
#include <QSettings>
#include <QWidget>
#include <catch2/catch_test_macros.hpp>

#include "window_placement.hpp"

using namespace hl2::gui;

namespace {
void EnsureApp() {
    if (!QCoreApplication::instance()) {
        static int argc = 1;
        static char arg0[] = "hl2_widget_tests";
        static char* argv[] = {arg0, nullptr};
        static QApplication app(argc, argv);
    }
    QCoreApplication::setOrganizationName("hl2-window-placement-test");   // (QSettings needs a name, and another test may have made the application without one)
    QCoreApplication::setApplicationName("hl2-window-placement-test");
}
}  // namespace

TEST_CASE("KeepOnAScreen leaves a reachable window exactly where it is and brings a lost one back", "[placement]") {
    EnsureApp();
    const QRect avail = QGuiApplication::primaryScreen()->availableGeometry();
    QWidget window;
    window.resize(300, 200);
    window.move(avail.left() + 120, avail.top() + 90);
    KeepOnAScreen(&window);
    CHECK(window.pos() == QPoint(avail.left() + 120, avail.top() + 90));   // already reachable: untouched

    window.move(avail.right() - 80, avail.top() + 50);   // mostly off the right edge: pulled fully on, same height
    KeepOnAScreen(&window);
    CHECK(window.pos() == QPoint(avail.right() - 299, avail.top() + 50));

    window.move(avail.left() + 100, avail.bottom() - 60);   // hanging off the bottom
    KeepOnAScreen(&window);
    CHECK(window.pos() == QPoint(avail.left() + 100, avail.bottom() - 199));

    window.move(avail.right() + 5000, avail.bottom() + 5000);   // its monitor is gone: nothing shows it
    KeepOnAScreen(&window);
    CHECK(avail.contains(window.pos()));
    CHECK(window.pos().x() + 300 <= avail.right() + 1);
}

TEST_CASE("RememberPlacement saves a window's geometry when it is hidden and restores it for the next window", "[placement]") {
    EnsureApp();
    QSettings().remove("placementTest/geometry");
    const QRect avail = QGuiApplication::primaryScreen()->availableGeometry();
    {
        QWidget first;
        RememberPlacement(&first, "placementTest/geometry");
        first.resize(333, 222);
        first.move(avail.left() + 150, avail.top() + 110);
        first.show();
        first.hide();   // saved here
    }
    QWidget second;
    RememberPlacement(&second, "placementTest/geometry");
    CHECK(second.size() == QSize(333, 222));
    INFO("saved pos " << second.pos().x() << "," << second.pos().y() << " avail " << avail.left() << "," << avail.top());
    CHECK(second.pos().x() == avail.left() + 150);
    CHECK(std::abs(second.pos().y() - (avail.top() + 110)) <= 40);   // (an unshown window's frame margins are only guessed by Qt: the title bar's height can show up here)
    QSettings().remove("placementTest/geometry");
}

TEST_CASE("the start-up bar spans the bottom of the usable screen area", "[placement]") {
    CHECK(hl2::gui::BottomBarGeometry(QRect(0, 0, 2560, 1392), 64) == QRect(0, 1328, 2560, 64));
    CHECK(hl2::gui::BottomBarGeometry(QRect(-1920, 40, 1920, 1040), 70) == QRect(-1920, 1010, 1920, 70));   // a screen to the left, taskbar on top
    CHECK(hl2::gui::BottomBarGeometry(QRect(0, 0, 800, 500), 900) == QRect(0, 0, 800, 500));
    CHECK(hl2::gui::BottomBarGeometry(QRect(0, 0, 2560, 1392), 64, 1600) == QRect(480, 1328, 1600, 64));   // only as wide as needed, centred
    CHECK(hl2::gui::BottomBarGeometry(QRect(0, 0, 800, 500), 60, 1600) == QRect(0, 440, 800, 60));
}

TEST_CASE("the control bar is made small at the bottom of the main screen, unless a panel is docked in it", "[placement]") {
    EnsureApp();
    const QRect avail = QGuiApplication::primaryScreen()->availableGeometry();
    QMainWindow window;
    auto* controls = new QWidget(&window);
    controls->setFixedSize(300, 40);
    window.setCentralWidget(controls);
    window.resize(700, 400);
    window.move(avail.left() + 50, avail.top() + 50);
    window.show();
    FitBarToScreenBottom(&window);
    CHECK(window.size() == QSize(300, 40));
    CHECK(window.geometry().bottom() == avail.bottom());
    CHECK(std::abs(window.geometry().center().x() - avail.center().x()) <= 1);

    auto* dock = new QDockWidget(&window);
    dock->setWidget(new QWidget(dock));
    window.addDockWidget(Qt::TopDockWidgetArea, dock);
    dock->show();
    window.resize(700, 400);
    FitBarToScreenBottom(&window);
    CHECK(window.height() >= 400);
}
