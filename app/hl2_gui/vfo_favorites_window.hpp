#pragma once

#include <QMainWindow>

class QCloseEvent;
namespace hl2::gui { class TableLookBoard; }

// GUI-parity Phase 2 (2026-08-13) - VfoFavoritesWindow: the VFO Favorites
// table, moved verbatim from
// CPP23's own old "VFO Favorites" dock into a standalone floating window.
//
// Constructed EAGERLY by MainWindow (not lazily on first toolbar click,
// unlike every other new window this port added) - see MainWindow's own
// BuildUi remarks for why: the global Ctrl+Alt+<N> hotkeys and the Touch
// Console's own favorite tiles both need MainWindow::_vfoFavoritesTable/
// _vfoFavoriteShortcuts to exist and be wired from process startup, not
// only after the user has opened this specific window at least once.
namespace hl2::gui {

class MainWindow;

class VfoFavoritesWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit VfoFavoritesWindow(MainWindow* mainWindow, QWidget* parent = nullptr);

    VfoFavoritesWindow(const VfoFavoritesWindow&) = delete;
    VfoFavoritesWindow& operator=(const VfoFavoritesWindow&) = delete;

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void BuildUi();

    MainWindow* _mainWindow; // not owned
    TableLookBoard* _lookBoard = nullptr;
};

} // namespace hl2::gui
