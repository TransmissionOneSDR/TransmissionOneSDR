// The tidied View menu (2026-11-29): entries move into submenus without changing, plugins stay at the end, and every name in the
// layout is checked against the main window's own source, so renaming an entry there cannot quietly drop it to the bottom.
#include <QAction>
#include <QApplication>
#include <QFile>
#include <QMenu>
#include <QRegularExpression>
#include <catch2/catch_test_macros.hpp>

#include "view_menu_layout.hpp"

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

QStringList Texts(const QList<QAction*>& actions) {
    QStringList texts;
    for (const QAction* action : actions) texts << (action->isSeparator() ? QStringLiteral("-") : action->text());
    return texts;
}

QMenu* Submenu(const QMenu& view, const QString& title) {
    for (QAction* action : view.actions()) {
        if (action->text() == title) return action->menu();
    }
    return nullptr;
}
}  // namespace

TEST_CASE("The View menu keeps everyday entries on top and groups the rest", "[viewmenu]") {
    EnsureApp();
    QMenu view;
    QAction* keyer = view.addAction("Voice Keyer");
    keyer->setShortcut(QKeySequence("Ctrl+Shift+K"));
    view.addAction("Some plugin");
    view.addAction("Settings");
    view.addAction("Show RX2");
    view.addAction("TX Log");
    QMenu* replay = view.addMenu("Instant Replay");
    replay->addAction("Replay last 10 seconds");

    ArrangeViewMenu(&view);

    const QStringList top = Texts(view.actions());
    CHECK(top.indexOf("Show RX2") < top.indexOf("Settings"));
    CHECK(top.indexOf("Settings") < top.indexOf("Audio and Voice"));
    CHECK(top.last() == "Some plugin");
    CHECK_FALSE(top.contains("Voice Keyer"));

    QMenu* audio = Submenu(view, "Audio and Voice");
    REQUIRE(audio);
    CHECK(audio->actions().contains(keyer));
    CHECK(keyer->shortcut() == QKeySequence("Ctrl+Shift+K"));
    CHECK(Texts(audio->actions()).contains("Instant Replay"));
    CHECK(Submenu(view, "Digital Modes")->menuAction()->isVisible() == false);   // nothing in it here

    const QStringList entries = Texts(ViewMenuEntries(&view));
    for (const char* name : {"Show RX2", "Settings", "Voice Keyer", "TX Log", "Some plugin", "Instant Replay"}) CHECK(entries.contains(name));
    CHECK_FALSE(entries.contains("Replay last 10 seconds"));   // only the layout's own submenus are looked into
}

TEST_CASE("Every View menu entry has one place in the layout", "[viewmenu]") {
    QString code;
    for (const char* path : {HL2_MAIN_WINDOW_SOURCE, HL2_MAIN_WINDOW_VOICE_SOURCE}) {
        QFile source(QString::fromUtf8(path));
        REQUIRE(source.open(QIODevice::ReadOnly));
        code += QString::fromUtf8(source.readAll());
    }
    QStringList names;
    for (const ViewMenuEntry& entry : ViewMenuLayout()) {
        if (entry.items.isEmpty()) names << entry.name;
        else names << entry.items;
    }
    names.removeAll("-");
    CHECK(names.removeDuplicates() == 0);
    for (const QString& name : names) {
        INFO(name.toStdString());
        CHECK((code.contains("addAction(\"" + name + "\")") || code.contains("addMenu(\"" + name + "\")")));
    }
    // ...and the other way round: nothing the main window puts on the View menu is missing from the layout.
    const QRegularExpression added(QStringLiteral("viewMenu->add(?:Action|Menu)\\(\"([^\"]+)\"\\)"));
    for (auto it = added.globalMatch(code); it.hasNext();) {
        const QString name = it.next().captured(1);
        INFO(name.toStdString());
        CHECK(names.contains(name));
    }
}
