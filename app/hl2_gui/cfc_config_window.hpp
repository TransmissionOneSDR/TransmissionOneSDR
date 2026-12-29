#pragma once

#include <QMainWindow>

class QCloseEvent;

// CfcConfigWindow (2026-08-13) - a popup opened FROM SettingsWindow's "TX
// CFC" tab (its own "Configure Curve..." button) rather than embedded
// directly in the tab. Rebuilt 2026-10-08 like the other equalisers: a
// compression graph and a post-EQ graph with draggable band dots, a fader
// strip per band, plus frequency and weight spin boxes (see BuildUi).
//
// The spin boxes (held by the hidden MainWindow::_cfcTable widget until this
// window claims them) are built EAGERLY by
// SettingsWindow (so MainWindow::OnCfcSettingsChanged always has a real
// widget to read, regardless of whether this popup has ever been opened -
// TX audio is frozen, see MainWindow's own friend-class remarks) but not
// added to any visible layout until this window's own first construction,
// which reparents it into its own central layout. Lazily constructed on
// first "Configure Curve..." click; hidden (not destroyed) on close, own
// QSettings geometry key - same pattern as every other new floating window
// in this port.
namespace hl2::gui {

class MainWindow;

class CfcConfigWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit CfcConfigWindow(MainWindow* mainWindow, QWidget* parent = nullptr);

    CfcConfigWindow(const CfcConfigWindow&) = delete;
    CfcConfigWindow& operator=(const CfcConfigWindow&) = delete;

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void BuildUi();

    MainWindow* _mainWindow; // not owned
};

} // namespace hl2::gui
