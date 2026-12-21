#include <QMenu>
#include "rx_spots_window.hpp"
#include "window_options_menu.hpp"

#include <QCheckBox>
#include <QCloseEvent>
#include <QTimer>
#include <QSettings>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QWidget>

#include "logbook_window.hpp"
#include "main_window.hpp"
#include "rx_spots_panel.hpp"
#include "dx_board.hpp"
#include "theme.hpp"
#include "window_placement.hpp"

namespace hl2::gui {

RxSpotsWindow::RxSpotsWindow(MainWindow* mainWindow, QWidget* parent) : QMainWindow(parent), _mainWindow(mainWindow) {
    WindowOptionsSpec menuSpec{true, {}, {}, true};   // right-click: this window's tick boxes and drop-downs
    menuSpec.extra = [this](QMenu& menu) {   // the speech switch first, where it is easy to find
        AddDxLookMenu(menu, [this] {
            if (_mainWindow->_rxSpotsPanel) _mainWindow->_rxSpotsPanel->ApplyLook();
            if (_mainWindow->_rxSpotsPanel2) _mainWindow->_rxSpotsPanel2->ApplyLook();
        }, false);
        auto* check = findChild<QCheckBox*>("speakSpotsCheck");
        if (!check) return;
        QAction* speak = menu.addAction("Speak new spots");
        speak->setCheckable(true);
        speak->setChecked(check->isChecked());
        connect(speak, &QAction::triggered, check, [check] { check->click(); });
    };
    EnableWindowOptionsMenu(this, menuSpec);
    OfferHudInOptionsMenu(this, "dxspots");
    BuildUi();

    QSettings settings;
    if (settings.contains("rxSpotsWindow/geometry")) restoreGeometry(settings.value("rxSpotsWindow/geometry").toByteArray());
    hl2::gui::KeepOnAScreen(this);
}

void RxSpotsWindow::closeEvent(QCloseEvent* event) {
    QSettings settings;
    settings.setValue("rxSpotsWindow/geometry", saveGeometry());
    event->ignore();
    hide();
}

void RxSpotsWindow::BuildUi() {
    setWindowTitle("Transmission One SDR DX Spots");
    MarkAsPanel(this);   // floating panels follow RX1's accent colour (see theme.hpp)
    setStyleSheet(PanelStyleSheet());
    resize(520, 420);

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);

    auto* tabs = new QTabWidget(central);
    _mainWindow->_rxSpotsPanel = new RxSpotsPanel(_mainWindow, /*isRx2=*/false, tabs);
    tabs->addTab(_mainWindow->_rxSpotsPanel, "RX1");
    _mainWindow->_rxSpotsPanel2 = new RxSpotsPanel(_mainWindow, /*isRx2=*/true, tabs);
    tabs->addTab(_mainWindow->_rxSpotsPanel2, "RX2");
    // The "Speak new DX spots" switch sits in the tab row, beside the RX1 and RX2 tabs (2026-11-22, user). It replaces the tick that was in Settings > Receive; the minimum gap
    // between announcements stays there. The choice is saved as rx/spotAnnounceEnabled, which MainWindow::AnnounceNewSpot reads.
    auto* speakCheck = new QCheckBox("Speak new spots", tabs);
    speakCheck->setObjectName("speakSpotsCheck");   // the DX spots HUD's "Speak spots" button works this same tick
    speakCheck->setChecked(QSettings().value("rx/spotAnnounceEnabled", false).toBool());
    connect(speakCheck, &QCheckBox::toggled, this, [mw = _mainWindow](bool on) {
        QSettings().setValue("rx/spotAnnounceEnabled", on);
        if (on) QTimer::singleShot(0, mw, [mw] { mw->EnsureSpotAnnouncementFeed(); });
        else mw->StopSpotSpeech();
    });
    tabs->setCornerWidget(speakCheck, Qt::TopRightCorner);
    KeepOutOfOptionsMenu(speakCheck);   // it is already at the top of the menu
    layout->addWidget(tabs);

    // Wire to the real DxClusterPanel/current tuned band immediately if
    // it already exists (window opened after the Logbook/DX Cluster has
    // already been used this session) - RxSpotsPanel's own SetDxClusterPanel
    // is a harmless no-op if there's nothing to wire yet, same as every
    // other lazy consumer of _logbookWindow already established
    // (SyncDxClusterServersToCurrentBand's own remarks).
    if (_mainWindow->_logbookWindow) {
        _mainWindow->_rxSpotsPanel->SetDxClusterPanel(_mainWindow->_logbookWindow->GetDxClusterPanel());
        _mainWindow->_rxSpotsPanel2->SetDxClusterPanel(_mainWindow->_logbookWindow->GetDxClusterPanel());
    }

    setCentralWidget(central);
}

} // namespace hl2::gui
