#include "keyboard_shortcuts.hpp"

#include <QDialog>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace hl2::gui {

const std::vector<ShortcutSection>& KeyboardShortcutSections() {
    static const std::vector<ShortcutSection> sections{
        {"Keys that can transmit",
         {{"Ctrl+Shift+F1 to F12", "Play voice keyer clip 1 to 12 on the air. Press again to stop it."},
          {"Ctrl+Alt+S", "Stop the voice keyer, including a repeat that is waiting."},
          {"Alt+F1 to F6", "Use RTTY / PSK macro 1 to 6: it goes in the transmit message box. During live typing it is sent."}}},
        {"Tuning and logging",
         {{"Ctrl+Alt+1 to 9", "Tune to VFO favourite 1 to 9."},
          {"Ctrl+Alt+Shift+1 to 9", "Tune to VFO favourite 10 to 18."},
          {"Ctrl+Shift+N", "Tune to the next needed spot."},
          {"Ctrl+Shift+Z", "Zero beat RX1 (CW): move the dial so the strongest Morse note lands on the CW pitch."},
          {"Ctrl+Shift+L", "Quick log: open the logbook with the frequency, band and mode filled in."}}},
        {"Recording and replay",
         {{"Ctrl+Alt+R", "Start or stop recording receive audio."},
          {"Ctrl+Shift+M", "Add a marker to the recording."},
          {"Ctrl+Shift+R", "Replay the last 30 seconds."}}},
        {"Screen",
         {{"Ctrl+K", "Find anything: type a window or setting and press Enter."},
          {"Ctrl+Shift+H", "Hide or show all HUDs."},
          {"Ctrl+Alt+Z", "Undo the last HUD change."},
          {"Ctrl+Shift+D", "Display Monitor Mode on or off."},
          {"Esc", "Leave full screen (Touch Console, QSL Cards, a HUD map) or touch layout editing; cancel dragging a HUD item."}}},
        {"Voice",
         {{"Ctrl+Shift+F", "Speak the frequency, mode and signal (needs the downloaded voice)."},
          {"Hold F12", "Say a voice command, then let go (when Voice Control is on)."},
          {"Ctrl+Shift+V", "Start or stop listening for one voice command (when Voice Control is on)."}}},
        {"In particular windows",
         {{"Enter", "Settings search: go to the next match. Logbook call or received-number box: log the contact."},
          {"Delete", "Logbook or VFO Favorites list: delete the selected entry."},
          {"Arrows, Page Up / Down", "QSL Cards: previous or next card."},
          {"Space", "QSL Cards: start or pause the slide show."},
          {"+  -  0", "QSL Cards: zoom in, zoom out, reset the zoom."},
          {"F or F11", "QSL Cards: full screen on or off."}}}};
    return sections;
}

QDialog* MakeKeyboardShortcutsDialog(QWidget* parent) {
    auto* dialog = new QDialog(parent);
    dialog->setObjectName("keyboardShortcutsDialog");
    dialog->setWindowTitle("Keyboard shortcuts");
    auto* layout = new QVBoxLayout(dialog);

    auto* tree = new QTreeWidget(dialog);
    tree->setColumnCount(2);
    tree->setHeaderLabels({"Keys", "What it does"});
    tree->setRootIsDecorated(false);
    tree->setItemsExpandable(false);
    tree->setSelectionMode(QAbstractItemView::NoSelection);
    tree->setWordWrap(true);
    tree->setToolTip("The program's keyboard shortcuts.");
    for (const ShortcutSection& section : KeyboardShortcutSections()) {
        auto* head = new QTreeWidgetItem(tree, {section.title});
        head->setFirstColumnSpanned(true);
        QFont bold = head->font(0);
        bold.setBold(true);
        head->setFont(0, bold);
        for (const ShortcutRow& row : section.rows) {
            auto* item = new QTreeWidgetItem(head, {row.keys, row.does});
            item->setToolTip(0, row.keys);
            item->setToolTip(1, "<qt>" + row.does.toHtmlEscaped() + "</qt>");   // the whole text, if the column cuts it short
        }
    }
    tree->expandAll();
    tree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    tree->header()->setStretchLastSection(true);
    layout->addWidget(tree, 1);

    auto* note = new QLabel("Most keys work while the main window is in front. MIDI controls are set up separately in Settings.", dialog);
    note->setWordWrap(true);
    layout->addWidget(note);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
    buttons->button(QDialogButtonBox::Close)->setToolTip("Closes this list.");
    QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::close);
    layout->addWidget(buttons);

    dialog->resize(820, 700);
    return dialog;
}

} // namespace hl2::gui
