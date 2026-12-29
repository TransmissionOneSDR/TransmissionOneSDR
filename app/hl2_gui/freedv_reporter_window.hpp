#pragma once

#include <QMainWindow>

class QCloseEvent;
class QTimer;

// FreeDV Reporter (qso.freedv.org), 2026-09-15 - moved out of Settings >
// FreeDV into its own standalone floating window (user: "can we have the
// freedv reporter use its on floating window"), same "thin QMainWindow
// shell, real widgets stored as MainWindow members" shape as
// VfoFavoritesWindow (see its own header remarks) - every control here is
// still MainWindow::_freeDvReporterXxx, just built by THIS window's BuildUi
// instead of the old Settings tab. See freedv_reporter_client.hpp
// for the real qso.freedv.org protocol this displays/drives.
//
// Constructed eagerly (not lazily on first View-menu click), same reasoning
// as VfoFavoritesWindow/SettingsWindow - MainWindow::OnFreeDvReporterSettingsChanged
// and PollFreeDvReporterState both read these widgets unconditionally
// (restore-time PersistCheck can fire before this window has ever been
// shown).
namespace hl2::gui {

class MainWindow;
class TableLookBoard;

class FreeDvReporterWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit FreeDvReporterWindow(MainWindow* mainWindow, QWidget* parent = nullptr);

    FreeDvReporterWindow(const FreeDvReporterWindow&) = delete;
    FreeDvReporterWindow& operator=(const FreeDvReporterWindow&) = delete;

    /// Restores the saved FreeDV settings into the controls. Called once the Settings window exists, as switching FreeDV on touches its controls.
    void RestoreFreeDvControls();

    /// Flashes a row of the station table: a station that has just appeared or started transmitting.
    void PulseRow(int row);

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void BuildUi();
    void PulseFreshRows();

    MainWindow* _mainWindow; // not owned
    QTimer* _pulseTimer = nullptr;
    TableLookBoard* _lookBoard = nullptr;
};

} // namespace hl2::gui
