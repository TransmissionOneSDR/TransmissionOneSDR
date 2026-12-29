// The right-click menu of a HUD / custom meter window (2026-11-26): it ticks the group's current look, writes the same customMeters/* keys
// as Settings > Display > Custom Meters, and greys out the HUD-only options for an ordinary window.
#include <QAction>
#include <QApplication>
#include <QMenu>
#include <QSettings>
#include <catch2/catch_test_macros.hpp>

#include "hud_options_menu.hpp"
#include "meter_widget.hpp"

using namespace hl2::gui;

namespace {
void EnsureApp() {
    if (!QCoreApplication::instance()) {
        static int argc = 1;
        static char arg0[] = "hl2_widget_tests";
        static char* argv[] = {arg0, nullptr};
        static QApplication app(argc, argv);
    }
    QCoreApplication::setOrganizationName("hl2-hud-menu-test");   // a settings area of its own: never the program's
    QCoreApplication::setApplicationName("hl2-hud-menu-test");
}

QAction* Find(QMenu& menu, const QString& text) {
    for (QAction* a : menu.actions()) {
        if (a->text() == text) return a;
    }
    return nullptr;
}

QAction* FindChoice(QMenu& menu, const QString& submenu, const QString& text) {
    QAction* sub = Find(menu, submenu);
    return (sub && sub->menu()) ? Find(*sub->menu(), text) : nullptr;
}
}  // namespace

TEST_CASE("HUD options menu ticks the current look and writes the Settings page's keys", "[hudmenu]") {
    EnsureApp();
    QSettings().clear();
    CustomMeterGroupDisplay display;
    display.mode = 1;
    display.opacityPercent = 73;   // not a preset: it must still be listed and ticked
    int changed = 0;
    HudOptionsMenuHooks hooks;
    hooks.changed = [&changed] { ++changed; };
    QMenu menu;
    FillHudOptionsMenu(menu, "g1", display, {"Arc"}, hooks);

    REQUIRE(FindChoice(menu, "Opacity", "73 %"));
    CHECK(FindChoice(menu, "Opacity", "73 %")->isChecked());
    CHECK(FindChoice(menu, "Show as", "HUD over RX1 spectrum")->isChecked());
    CHECK_FALSE(Find(menu, "Bold"));           // bold and the text outline are not options
    CHECK_FALSE(Find(menu, "Text outline"));
    CHECK(Find(menu, "Lock position")->isEnabled());

    FindChoice(menu, "Opacity", "50 %")->trigger();
    CHECK(QSettings().value("customMeters/groupOpacity/g1").toInt() == 50);
    FindChoice(menu, "Show as", "Inside the TX Meters window")->trigger();
    CHECK(QSettings().value("customMeters/groupMode/g1").toInt() == 4);
    FindChoice(menu, "Meter style", "Arc")->trigger();
    CHECK(QSettings().value("customMeters/groupStyle/g1").toString() == "Arc");
    Find(menu, "Lock position")->trigger();
    CHECK(QSettings().value("customMeters/groupLockPosition/g1").toBool());
    CHECK(changed == 4);
    QSettings().clear();
}

TEST_CASE("HUD-only options are left out of an own window, and a docked group shows where it is", "[hudmenu]") {
    EnsureApp();
    CustomMeterGroupDisplay display;   // own window
    int hidden = 0, all = 0;
    HudOptionsMenuHooks hooks;
    hooks.hideWindow = [&hidden] { ++hidden; };
    hooks.allOptions = [&all] { ++all; };
    QMenu menu;
    FillHudOptionsMenu(menu, "g2", display, {}, hooks);
    for (const char* name : {"Opacity", "Backing", "Width", "Lock position", "Lock items", "Free on desktop",
                             "On top of all programs", "Click through (turn off again in Settings)"}) {
        INFO(name);
        CHECK_FALSE(Find(menu, name));
    }
    CHECK(Find(menu, "Size"));
    CHECK_FALSE(Find(menu, "Reset size"));   // an own window has no grip
    display.mode = 2;
    QMenu asHud;
    FillHudOptionsMenu(asHud, "g2", display, {}, hooks);
    CHECK_FALSE(Find(asHud, "Link with other HUDs"));   // HUDs are not linked any more
    CHECK(Find(asHud, "Reset size"));   // a HUD is sized with its grip: no Size or Width choices
    CHECK_FALSE(Find(asHud, "Size"));
    CHECK_FALSE(Find(asHud, "Width"));
    display.mode = 0;

    QMenu forEq;   // a graphic EQ has looks of its own: no meter or text options
    FillHudOptionsMenu(forEq, "g2", display, {"Arc"}, hooks, {false, false});
    for (const char* name : {"Meter style", "Choose font...", "Bold", "Text outline"}) {
        INFO(name);
        CHECK_FALSE(Find(forEq, name));
    }
    CHECK(Find(forEq, "Size"));
    CHECK(Find(forEq, "Show as"));
    Find(menu, "Hide this window")->trigger();
    CHECK_FALSE(Find(menu, "All options in Settings..."));
    Find(menu, "This window's settings...")->trigger();
    CHECK(hidden == 1);
    CHECK(all == 1);

    display.dock = 1;   // inside the RX Meters window
    QMenu docked;
    FillHudOptionsMenu(docked, "g2", display, {}, hooks);
    CHECK(FindChoice(docked, "Show as", "Inside the RX Meters window")->isChecked());
}

TEST_CASE("An RX graphic EQ's looks go to the top of the HUD menu", "[hudmenu]") {
    EnsureApp();
    QMenu menu;
    menu.addAction("Size");
    int look = -1;
    bool gradient = false, animate = true;
    InsertHudEqLookChoices(menu, "RX1 EQ graphic", {"A. One", "B. Two"}, 0, false, true, [&](int l, bool g, bool a) {
        look = l;
        gradient = g;
        animate = a;
    });
    REQUIRE(Find(menu, "A. One"));
    CHECK(Find(menu, "A. One")->isChecked());
    CHECK(menu.actions().indexOf(Find(menu, "Animate")) < menu.actions().indexOf(Find(menu, "Size")));
    Find(menu, "B. Two")->trigger();
    CHECK(look == 1);
    CHECK(animate);
    Find(menu, "Gradient fills")->trigger();
    CHECK(gradient);
}

TEST_CASE("With Low power mode on, the EQ menu says why nothing moves", "[hudmenu]") {
    EnsureApp();
    QMenu menu;
    InsertHudEqLookChoices(menu, "RX1 EQ graphic", {"A. One"}, 0, false, true, [](int, bool, bool) {}, true);
    QAction* animate = Find(menu, "Animate (stopped: Low power mode is on)");
    REQUIRE(animate);
    CHECK_FALSE(animate->isEnabled());
    CHECK_FALSE(animate->isChecked());
}

TEST_CASE("A group in its own window offers the change to a HUD at the top of its menu", "[hudmenu]") {
    EnsureApp();
    CustomMeterGroupDisplay display;
    int changes = 0;
    HudOptionsMenuHooks hooks;
    hooks.changed = [&changes] { ++changes; };
    QMenu window;
    FillHudOptionsMenu(window, "directhud", display, {}, hooks);
    QAction* rx2 = Find(window, "Change to a HUD over the RX2 spectrum");
    REQUIRE(rx2);
    CHECK(window.actions().constFirst()->text() == "Change to a HUD over the RX1 spectrum");
    rx2->trigger();
    CHECK(changes == 1);
    CHECK(QSettings().value("customMeters/groupMode/directhud").toInt() == 2);
    QSettings().remove("customMeters/groupMode/directhud");

    display.mode = 1;
    QMenu asHud;   // already a HUD: nothing to change to
    FillHudOptionsMenu(asHud, "directhud", display, {}, hooks);
    CHECK_FALSE(Find(asHud, "Change to a HUD over the RX1 spectrum"));
}

TEST_CASE("A voice keyer HUD menu offers its own choices and nothing that sends a clip or drops the safeguard", "[hudmenu]") {
    EnsureApp();
    QMenu menu;
    menu.addAction("Hide this window");
    int columns = 0, armSecs = 0, opened = 0;
    InsertHudVoiceKeyerChoices(menu, 2, 10, true, [&](int c, int s) { columns = c; armSecs = s; }, [&opened] { ++opened; });
    CHECK(menu.actions().constLast()->text() == "Hide this window");
    QAction* three = FindChoice(menu, "Button columns", "3");
    REQUIRE(three);
    three->trigger();
    CHECK(columns == 3);
    CHECK(armSecs == 10);
    QAction* longer = FindChoice(menu, "Arm stays on for", "30 s");
    REQUIRE(longer);
    longer->trigger();
    CHECK(columns == 2);
    CHECK(armSecs == 30);
    QAction* open = Find(menu, "Open the Voice Keyer window");
    REQUIRE(open);
    open->trigger();
    CHECK(opened == 1);
    for (const QAction* action : menu.actions()) {
        CHECK_FALSE(action->text().contains("Play"));
        CHECK_FALSE(action->text().contains("Safeguard"));
    }
    QMenu unguarded;   // with the safeguard off there is no Arm time to choose
    InsertHudVoiceKeyerChoices(unguarded, 2, 10, false, [](int, int) {}, {});
    CHECK_FALSE(Find(unguarded, "Arm stays on for"));
}

TEST_CASE("An antenna switch HUD menu offers its layout choices and nothing that switches an antenna", "[hudmenu]") {
    EnsureApp();
    QMenu menu;
    menu.addAction("Hide this window");
    int columns = 0, opened = 0;
    bool showAuto = true, showWifi = true;
    InsertHudAntennaChoices(menu, 2, true, true, [&](int c, bool a, bool w) { columns = c; showAuto = a; showWifi = w; }, [&opened] { ++opened; });
    QAction* four = FindChoice(menu, "Port button columns", "4");
    REQUIRE(four);
    four->trigger();
    CHECK(columns == 4);
    QAction* wifi = Find(menu, "Show the WiFi line");
    REQUIRE(wifi);
    wifi->trigger();
    CHECK(columns == 2);
    CHECK(showAuto);
    CHECK_FALSE(showWifi);
    Find(menu, "Open the Antenna Switch window")->trigger();
    CHECK(opened == 1);
}

TEST_CASE("Meter names share one title size that only Title size changes", "[hudmenu][titles]") {
    EnsureApp();
    hl2::gui::MeterWidget small, large;
    large.SetUiScale(2.0);
    const int before = small.sizeHint().height();
    CHECK(large.sizeHint().height() == before * 2);   // at the starting size the meter's own scale works as it did
    small.SetTitlePercent(250);
    CHECK(small.sizeHint().height() > before);        // a larger name gets a taller row, the bar keeps its room
    small.SetTitlePercent(100);
    CHECK(small.sizeHint().height() == before);
    small.SetTitlePercent(5000);
    CHECK(small.TitlePercent() == 300);
}

TEST_CASE("The five HUD meter designs are no longer offered", "[hudmenu]") {
    const QStringList styles = MeterWidget::AvailableStyles();
    CHECK(styles.contains("Bar"));
    CHECK(styles.filter("HUD").isEmpty());
}

// 2026-11-30, user: "set free on desktop as default".
TEST_CASE("Free on desktop is the default, and old saved offs are switched on once only", "[hudmenu]") {
    EnsureApp();
    CHECK(CustomMeterGroupDisplay{}.freeDesktop);
    QSettings settings;
    settings.clear();
    settings.setValue("customMeters/groupFreeDesktop/old", false);      // saved by the Settings page, never chosen
    settings.setValue("customMeters/groupFreeDesktop/already", true);
    settings.setValue("customMeters/groupDesktopPos/already", QPoint(10, 20));
    settings.setValue("customMeters/groupOpacity/old", 50);
    ApplyFreeDesktopDefault(settings);
    CHECK_FALSE(settings.contains("customMeters/groupFreeDesktop/old"));
    CHECK(settings.value("customMeters/groupFreeDesktop/old", true).toBool());
    CHECK(settings.value("customMeters/groupFreeDesktop/already").toBool());
    CHECK(settings.value("customMeters/groupDesktopPos/already").toPoint() == QPoint(10, 20));
    CHECK(settings.value("customMeters/groupOpacity/old").toInt() == 50);   // nothing else is touched

    settings.setValue("customMeters/groupFreeDesktop/old", false);          // switched off by the operator afterwards
    ApplyFreeDesktopDefault(settings);
    CHECK_FALSE(settings.value("customMeters/groupFreeDesktop/old", true).toBool());
    settings.clear();
}