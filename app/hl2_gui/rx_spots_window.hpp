#pragma once

#include <QMainWindow>

class QCloseEvent;

// DX Spots window, 2026-09-28 - a real floating window (user: "i dont
// like where the new spots panel is can you just make that another
// floating window like the amplifier panels etc"), replacing the first
// pass of this same feature (embedded directly below the waterfall in
// each RX window). Same hide-not-close/lazily-constructed/geometry-
// persisted-via-QSettings pattern as LogbookWindow/StatsWindow/MapsWindow
// (a resizable table, so this follows those rather than the fixed-content
// AmplifierWindow/TxMetersWindow's own EnableAutoHeight convention).
//
// Hosts BOTH receivers' own RxSpotsPanel (see that class's own header
// remarks) as two tabs (RX1/RX2), not two separate windows - one window
// to open/close/park somewhere, matching the user's own singular "a
// floating window" ask.
namespace hl2::gui {

class MainWindow;
class RxSpotsPanel;

class RxSpotsWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit RxSpotsWindow(MainWindow* mainWindow, QWidget* parent = nullptr);

    RxSpotsWindow(const RxSpotsWindow&) = delete;
    RxSpotsWindow& operator=(const RxSpotsWindow&) = delete;

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void BuildUi();

    MainWindow* _mainWindow; // not owned
};

} // namespace hl2::gui
