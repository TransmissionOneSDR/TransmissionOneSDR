// Help > Keyboard shortcuts (2026-11-29): the fixed keys written in the main window's source must all be in the list, so a new one
// cannot be added without it, and the window shows every row.
#include <QApplication>
#include <QDialog>
#include <QFile>
#include <QRegularExpression>
#include <QTreeWidget>
#include <catch2/catch_test_macros.hpp>

#include "keyboard_shortcuts.hpp"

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

TEST_CASE("Every fixed key in the main window is in the shortcuts list", "[shortcuts]") {
    QStringList listed;
    for (const ShortcutSection& section : KeyboardShortcutSections()) {
        for (const ShortcutRow& row : section.rows) listed << row.keys;
    }
    QFile source(QStringLiteral(HL2_MAIN_WINDOW_SOURCE));
    REQUIRE(source.open(QIODevice::ReadOnly));
    const QString code = QString::fromUtf8(source.readAll());
    const QRegularExpression fixedKey(QStringLiteral("QKeySequence\\(\"([^\"%]+)\"\\)"));
    int found = 0;
    for (auto it = fixedKey.globalMatch(code); it.hasNext(); ++found) {
        const QString keys = it.next().captured(1);
        INFO(keys.toStdString());
        CHECK(listed.contains(keys));
    }
    CHECK(found >= 10);
}

TEST_CASE("The shortcuts window shows every row, with the transmitting keys first", "[shortcuts]") {
    EnsureApp();
    QDialog* dialog = MakeKeyboardShortcutsDialog(nullptr);
    auto* tree = dialog->findChild<QTreeWidget*>();
    REQUIRE(tree);
    const auto& sections = KeyboardShortcutSections();
    REQUIRE(tree->topLevelItemCount() == static_cast<int>(sections.size()));
    CHECK(tree->topLevelItem(0)->text(0) == "Keys that can transmit");
    for (int i = 0; i < tree->topLevelItemCount(); ++i) {
        CHECK(tree->topLevelItem(i)->childCount() == static_cast<int>(sections[static_cast<std::size_t>(i)].rows.size()));
        CHECK(tree->topLevelItem(i)->isExpanded());
    }
    CHECK_FALSE(dialog->isModal());
    delete dialog;
}
