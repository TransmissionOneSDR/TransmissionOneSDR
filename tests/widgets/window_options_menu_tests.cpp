// The right-click menu of a window (2026-11-26): it repeats the window's own tick boxes and drop-downs and works them like a click,
// leaves out hidden and kept-out controls, offers Settings-page options, and offers none of a window's controls unless asked to.
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QHelpEvent>
#include <QToolTip>
#include <QWidget>
#include <catch2/catch_test_macros.hpp>

#include "window_options_menu.hpp"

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

QAction* Find(const QMenu& menu, const QString& text) {
    for (QAction* a : menu.actions()) {
        if (a->text() == text) return a;
    }
    return nullptr;
}
}  // namespace

TEST_CASE("Window options menu works the window's own tick boxes and drop-downs", "[windowmenu]") {
    EnsureApp();
    QWidget window;
    auto* layout = new QVBoxLayout(&window);
    auto* mirror = new QCheckBox("&Mirror", &window);
    layout->addWidget(mirror);
    auto* form = new QFormLayout();
    auto* combo = new QComboBox(&window);
    combo->addItems({"Small", "Large"});
    form->addRow("Picture size:", combo);
    layout->addLayout(form);
    auto* group = new QGroupBox("Speech", &window);
    auto* groupLayout = new QVBoxLayout(group);
    auto* enable = new QCheckBox("Enable", group);
    groupLayout->addWidget(enable);
    layout->addWidget(group);
    auto* txGroup = new QGroupBox("Transmit", &window);
    auto* txLayout = new QVBoxLayout(txGroup);
    txLayout->addWidget(new QCheckBox("Send over the air", txGroup));
    KeepOutOfOptionsMenu(txGroup);
    layout->addWidget(txGroup);
    auto* hidden = new QCheckBox("Hidden option", &window);
    layout->addWidget(hidden);
    hidden->hide();

    int chosen = -1;
    QObject::connect(combo, &QComboBox::activated, &window, [&chosen](int i) { chosen = i; });
    QMenu menu;
    FillWindowOptionsMenu(menu, &window, {true, {}, {}, true});

    REQUIRE(Find(menu, "Mirror"));
    REQUIRE(Find(menu, "Speech: Enable"));
    CHECK_FALSE(Find(menu, "Send over the air"));
    CHECK_FALSE(Find(menu, "Hidden option"));
    CHECK(Find(menu, "Close this window"));
    Find(menu, "Mirror")->trigger();
    CHECK(mirror->isChecked());

    REQUIRE(Find(menu, "Picture size"));
    QMenu* sizes = Find(menu, "Picture size")->menu();
    REQUIRE(sizes);
    CHECK(Find(*sizes, "Small")->isChecked());
    Find(*sizes, "Large")->trigger();
    CHECK(combo->currentIndex() == 1);
    CHECK(chosen == 1);   // windows that listen only for the user's choice hear it too
}

TEST_CASE("Window options menu offers only what the window allows", "[windowmenu]") {
    EnsureApp();
    QWidget window;
    auto* layout = new QVBoxLayout(&window);
    layout->addWidget(new QCheckBox("Auto (band-follow)", &window));
    layout->addWidget(new QCheckBox("Auto-show QSL card", &window));

    QMenu none;
    FillWindowOptionsMenu(none, &window, {false, {}, {}, true});
    CHECK_FALSE(Find(none, "Auto (band-follow)"));
    CHECK_FALSE(Find(none, "Auto-show QSL card"));
    CHECK(Find(none, "Close this window"));

    QMenu listed;
    FillWindowOptionsMenu(listed, &window, {true, {"Auto-show QSL card"}, {}, false});
    CHECK(Find(listed, "Auto-show QSL card"));
    CHECK_FALSE(Find(listed, "Auto (band-follow)"));
    CHECK_FALSE(Find(listed, "Close this window"));

    // An option that lives on the Settings page: worked although that page is not showing.
    QComboBox style;
    style.addItems({"Bar", "Arc"});
    QMenu extras;
    FillWindowOptionsMenu(extras, &window, {false, {}, {{"Meter style", [&style]() -> QWidget* { return &style; }}}, true});
    REQUIRE(Find(extras, "Meter style"));
    Find(*Find(extras, "Meter style")->menu(), "Arc")->trigger();
    CHECK(style.currentText() == "Arc");

    int opened = 0;
    QStringList followed;
    SetWindowOptionsSettingsOpener([&opened, &followed](const SettingsLink& link) { ++opened; followed = link.tabs; });
    QMenu withSettings;
    FillWindowOptionsMenu(withSettings, &window, {false, {}, {}, true, {}, {ReceiverLink(2), MeterLookLink()}});
    REQUIRE(Find(withSettings, "RX2 receiver settings..."));
    REQUIRE(Find(withSettings, "Meter style settings..."));
    CHECK_FALSE(Find(withSettings, "Open Settings..."));
    Find(withSettings, "RX2 receiver settings...")->trigger();
    CHECK(followed == QStringList{"Receive", "RX2"});
    CHECK(opened == 1);
    QMenu unrelated;   // a window with nothing of its own in Settings is not offered them
    FillWindowOptionsMenu(unrelated, &window, {false, {}, {}, true});
    CHECK_FALSE(Find(unrelated, "RX2 receiver settings..."));
    SetWindowOptionsSettingsOpener({});
}

TEST_CASE("A right-click on a window's empty area opens its menu", "[windowmenu]") {
    EnsureApp();
    QWidget window;
    auto* layout = new QVBoxLayout(&window);
    auto* label = new QLabel("just text", &window);
    layout->addWidget(label);
    EnableWindowOptionsMenu(&window, {false, {}, {}, true});
    // Sent to a child with no menu of its own, the click travels up to the window.
    QContextMenuEvent event(QContextMenuEvent::Mouse, QPoint(1, 1), QPoint(10, 10));
    QApplication::sendEvent(label, &event);
    auto* popup = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    REQUIRE(popup);
    CHECK(Find(*popup, "Close this window"));
    popup->close();
}

TEST_CASE("Controls moved into the menu leave the window but are still offered", "[windowmenu]") {
    EnsureApp();
    QWidget window;
    auto* layout = new QVBoxLayout(&window);
    auto* run = new QCheckBox("Skim CW", &window);
    auto* clear = new QPushButton("Clear", &window);
    clear->setProperty("optionsMenuText", "Clear the list");
    auto* stays = new QPushButton("Stays in the window", &window);
    auto* table = new QTableWidget(2, 2, &window);
    for (QWidget* w : {static_cast<QWidget*>(run), static_cast<QWidget*>(clear), static_cast<QWidget*>(stays), static_cast<QWidget*>(table)})
        layout->addWidget(w);
    MoveToOptionsMenu(run);
    MoveToOptionsMenu(clear);
    int cleared = 0;
    QObject::connect(clear, &QPushButton::clicked, &window, [&cleared] { ++cleared; });
    window.show();
    CHECK_FALSE(run->isVisible());
    CHECK_FALSE(clear->isVisible());

    EnableWindowOptionsMenu(&window, {true, {}, {}, true});
    // A table fills most of such a window: a right-click on it has to reach the window's menu.
    QContextMenuEvent event(QContextMenuEvent::Mouse, QPoint(1, 1), QPoint(10, 10));
    QApplication::sendEvent(table->viewport(), &event);
    auto* popup = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    REQUIRE(popup);
    CHECK_FALSE(Find(*popup, "Stays in the window"));
    REQUIRE(Find(*popup, "Skim CW"));
    REQUIRE(Find(*popup, "Clear the list"));
    Find(*popup, "Skim CW")->trigger();
    CHECK(run->isChecked());
    Find(*popup, "Clear the list")->trigger();
    CHECK(cleared == 1);
    popup->close();
}

TEST_CASE("A drop-down is never called just Selection list in a menu", "[windowmenu]") {
    EnsureApp();
    QWidget window;
    auto* layout = new QVBoxLayout(&window);
    auto* combo = new QComboBox(&window);
    combo->addItems({"200 Hz", "500 Hz"});
    combo->setAccessibleName("Selection list");
    layout->addWidget(combo);
    QMenu menu;
    FillWindowOptionsMenu(menu, &window, {true, {}, {}, false});
    CHECK_FALSE(Find(menu, "Selection list"));
    CHECK(Find(menu, "Choice (now: 200 Hz)"));
}

TEST_CASE("Choices can be listed in the menu itself", "[windowmenu]") {
    EnsureApp();
    QWidget page;
    QComboBox graphic;
    graphic.addItems({"Classic (graph and sliders)", "A. Curve", "B. Bars"});
    QMenu menu;
    FillWindowOptionsMenu(menu, &page, {false, {}, {}, false, {{"RX1 EQ graphic", [&graphic]() -> QWidget* { return &graphic; }}}});
    REQUIRE(Find(menu, "B. Bars"));
    CHECK(Find(menu, "Classic (graph and sliders)")->isChecked());
    Find(menu, "B. Bars")->trigger();
    CHECK(graphic.currentIndex() == 2);
}

TEST_CASE("A window with a matching HUD offers to change to it, over a spectrum that is on screen", "[windowmenu]") {
    EnsureApp();
    QString changedKey;
    int changedRx = 0;
    SetWindowOptionsHudHooks({[](int rx) { return rx == 1; },
                              [&](QWidget*, const QString& key, int rx) {
                                  changedKey = key;
                                  changedRx = rx;
                              }});
    QWidget window;
    QMenu without;
    FillWindowOptionsMenu(without, &window, {false, {}, {}, true});
    CHECK_FALSE(Find(without, "Change to a HUD over the RX1 spectrum"));

    OfferHudInOptionsMenu(&window, "rotator");
    QMenu menu;
    FillWindowOptionsMenu(menu, &window, {false, {}, {}, true});
    QAction* rx2 = Find(menu, "Change to a HUD over the RX2 spectrum (RX2 is not on screen)");
    REQUIRE(rx2);
    CHECK_FALSE(rx2->isEnabled());
    QAction* rx1 = Find(menu, "Change to a HUD over the RX1 spectrum");
    REQUIRE(rx1);
    rx1->trigger();
    CHECK(changedKey.isEmpty());   // not while the menu is still open
    QCoreApplication::processEvents();
    CHECK(changedKey == "rotator");
    CHECK(changedRx == 1);
    SetWindowOptionsHudHooks({});
}

TEST_CASE("Menu items show the tooltip of the control they work", "[windowmenu]") {
    EnsureApp();
    QWidget window;
    auto* layout = new QVBoxLayout(&window);
    auto* own = new QCheckBox("Has its own", &window);
    own->setToolTip("Own words.");
    auto* listed = new QCheckBox("In the list", &window);
    auto* none = new QCheckBox("No tooltip", &window);
    for (auto* box : {own, listed, none}) layout->addWidget(box);
    SetWindowOptionsTooltipSource([listed](QWidget* w) { return w == listed ? QStringLiteral("From the list.") : QString(); });
    QMenu menu;
    FillWindowOptionsMenu(menu, &window, {true, {}, {}, true});
    CHECK(menu.toolTipsVisible());
    CHECK(Find(menu, "Has its own")->toolTip() == "Own words.");
    CHECK(Find(menu, "In the list")->toolTip() == "From the list.");
    CHECK(Find(menu, "Close this window")->toolTip().startsWith("Closes this window."));

    // What the menu pops up under the pointer: the explanation, and nothing (not the item's own name) where there is none.
    menu.popup(QPoint(50, 50));
    const auto hover = [&menu](const QString& item) {
        QToolTip::hideText();
        QCoreApplication::processEvents();
        const QPoint at = menu.actionGeometry(Find(menu, item)).center();
        QHelpEvent help(QEvent::ToolTip, at, menu.mapToGlobal(at));
        QApplication::sendEvent(&menu, &help);
        return QToolTip::text();
    };
    CHECK(hover("In the list") == "From the list.");
    CHECK(hover("No tooltip") != "No tooltip");
    menu.close();
    SetWindowOptionsTooltipSource({});
}
