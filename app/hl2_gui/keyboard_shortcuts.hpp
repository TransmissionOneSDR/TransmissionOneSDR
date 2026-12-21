#pragma once

// Help > Keyboard shortcuts (2026-11-29): one list of the program's keys. A key added elsewhere must be added here too;
// keyboard_shortcuts_tests.cpp checks the menu and main-window ones against their source.

#include <vector>

#include <QString>

class QDialog;
class QWidget;

namespace hl2::gui {

struct ShortcutRow {
    QString keys;
    QString does;
};

struct ShortcutSection {
    QString title;
    std::vector<ShortcutRow> rows;
};

const std::vector<ShortcutSection>& KeyboardShortcutSections();

/// The list in its own window (not modal, so the keys can be tried with it open). The caller shows it.
QDialog* MakeKeyboardShortcutsDialog(QWidget* parent);

} // namespace hl2::gui
