#include "freedv_reporter_window.hpp"
#include "window_options_menu.hpp"
#include <QMenu>

#include <QAbstractItemView>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QSettings>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include <cmath>

#include "digital_filter_width.hpp"
#include "main_window.hpp"
#include "pulse_highlight.hpp"
#include "settings_persist.hpp"
#include "table_look_board.hpp"
#include "theme.hpp"
#include "window_placement.hpp"

namespace hl2::gui {

FreeDvReporterWindow::FreeDvReporterWindow(MainWindow* mainWindow, QWidget* parent)
    : QMainWindow(parent), _mainWindow(mainWindow) {
    EnableWindowOptionsMenu(this, {true, {}, {}, true, {}, {}, [this](QMenu& menu) { _mainWindow->AddFreeDvSortMenu(menu, false); if (_lookBoard) _lookBoard->AddLookMenu(menu); }});   // right-click: this window's tick boxes and drop-downs, and the look
    OfferHudInOptionsMenu(this, "freedv");
    BuildUi();
}

void FreeDvReporterWindow::closeEvent(QCloseEvent* event) {
    // "shown" persisted in MainWindow's own destructor, not here - same
    // convention as every other floating window (this closeEvent also
    // fires on whole-app quit, not just a user closing this one window).
    QSettings().setValue("freeDvReporterWindow/geometry", saveGeometry());
    event->ignore();
    hide();
}

void FreeDvReporterWindow::BuildUi() {
    setWindowTitle("Transmission One SDR FreeDV Reporter");
    MarkAsPanel(this);   // floating panels follow RX1's accent colour (see theme.hpp)
    setStyleSheet(PanelStyleSheet());
    resize(420, 620);
    // Reopens where it was last left (user, 2026-10-15), same blob scheme as VFO Favorites.
    QSettings settings;
    if (settings.contains("freeDvReporterWindow/geometry")) restoreGeometry(settings.value("freeDvReporterWindow/geometry").toByteArray());
    KeepOnAScreen(this); // 2026-11-22: stays on the screen it was on, see window_placement.hpp

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);

    // FreeDV Reporter (qso.freedv.org) - see freedv_reporter_client.hpp's
    // own remarks for the real protocol this implements. Both directions
    // available: "Report My Activity" checked (default) publishes this
    // station's own callsign/grid/frequency/TX state alongside viewing
    // everyone else's, same as the real FreeDV GUI; unchecked, this app
    // still connects and shows the live table (the protocol's own "view"
    // role) without ever publishing this station's own identity.
    auto* idRow = new QWidget(central);
    auto* idLayout = new QHBoxLayout(idRow);
    idLayout->setContentsMargins(0, 0, 0, 0);
    idLayout->addWidget(new QLabel("Callsign:", idRow));
    _mainWindow->_freeDvReporterCallsignEdit = new QLineEdit(idRow);
    _mainWindow->_freeDvReporterCallsignEdit->setMaximumWidth(90); // callsigns top out around 10 chars
    idLayout->addWidget(_mainWindow->_freeDvReporterCallsignEdit);
    idLayout->addWidget(new QLabel("Grid Square:", idRow));
    _mainWindow->_freeDvReporterGridSquareEdit = new QLineEdit(idRow);
    _mainWindow->_freeDvReporterGridSquareEdit->setMaximumWidth(70); // Maidenhead grid squares are exactly 6 chars
    idLayout->addWidget(_mainWindow->_freeDvReporterGridSquareEdit);
    idLayout->addStretch();
    layout->addWidget(idRow);
    PersistLineEdit(_mainWindow->_freeDvReporterCallsignEdit, "freedvreporter/callsign");
    PersistLineEdit(_mainWindow->_freeDvReporterGridSquareEdit, "freedvreporter/gridSquare");

    auto* togglesRow = new QWidget(central);
    auto* togglesLayout = new QHBoxLayout(togglesRow);
    togglesLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_freeDvReporterEnabledCheck = new QCheckBox("Enable FreeDV Reporter", togglesRow);
    MoveToOptionsMenu(_mainWindow->_freeDvReporterEnabledCheck);
    _mainWindow->_freeDvReporterReportActivityCheck = new QCheckBox("Report My Activity", togglesRow);
    _mainWindow->_freeDvReporterReportActivityCheck->setChecked(true);
    MoveToOptionsMenu(_mainWindow->_freeDvReporterReportActivityCheck);
    _mainWindow->_freeDvAutoTuneCheck = new QCheckBox("Auto tune to stations on transmit", togglesRow);
    _mainWindow->_freeDvAutoTuneCheck->setToolTip("With FreeDV on, tunes to a station when it starts transmitting. Stays with it until 10 s after it stops, "
                                                  "and leaves you alone for a minute after you tune by hand. Never tunes while you transmit.");
    PersistCheck(_mainWindow->_freeDvAutoTuneCheck, "freedvreporter/autoTune");
    MoveToOptionsMenu(_mainWindow->_freeDvAutoTuneCheck);
    _mainWindow->_freeDvAutoTuneAnyBandCheck = new QCheckBox("Auto tune on any band", togglesRow);
    _mainWindow->_freeDvAutoTuneAnyBandCheck->setToolTip("Off: auto tune stays on the band you are on. On: it may change band (check your antenna before you transmit).");
    PersistCheck(_mainWindow->_freeDvAutoTuneAnyBandCheck, "freedvreporter/autoTuneAnyBand");
    MoveToOptionsMenu(_mainWindow->_freeDvAutoTuneAnyBandCheck);
    _mainWindow->_freeDvFollowModeCheck = new QCheckBox("Switch to the station's FreeDV version", togglesRow);
    _mainWindow->_freeDvFollowModeCheck->setChecked(true);
    _mainWindow->_freeDvFollowModeCheck->setToolTip("With FreeDV on, sets the FreeDV Mode (FreeDV 1600, RADE V1 or RADE V2) to the one the station uses, when auto tune follows "
                                                    "it or you double-click it. Stations on a version this program does not have (700D, 2020) leave the Mode as it is. "
                                                    "Not while a station is already decoding, and never while you transmit. RADE V2 is receive only.");
    PersistCheck(_mainWindow->_freeDvFollowModeCheck, "freedvreporter/followMode");
    MoveToOptionsMenu(_mainWindow->_freeDvFollowModeCheck);
    // "Report My Activity" is restored before "Enable", so the first connection already uses it.
    PersistCheck(_mainWindow->_freeDvReporterReportActivityCheck, "freedvreporter/reportActivity");
    connect(_mainWindow->_freeDvReporterReportActivityCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnFreeDvReporterSettingsChanged);
    connect(_mainWindow->_freeDvReporterEnabledCheck, &QCheckBox::toggled, _mainWindow, &MainWindow::OnFreeDvReporterSettingsChanged);
    PersistCheck(_mainWindow->_freeDvReporterEnabledCheck, "freedvreporter/enabled");
    // A newly typed callsign or grid square reconnects, so it takes effect straight away.
    for (QLineEdit* edit : {_mainWindow->_freeDvReporterCallsignEdit, _mainWindow->_freeDvReporterGridSquareEdit}) {
        connect(edit, &QLineEdit::editingFinished, _mainWindow, [edit, mw = _mainWindow] {
            if (!edit->isModified()) return;
            edit->setModified(false);
            mw->OnFreeDvReporterSettingsChanged();
        });
    }
    auto* togglesState = new QLabel(togglesRow);
    const auto showToggles = [togglesState, mw = _mainWindow] {
        togglesState->setText(QString("Reporter %1, reporting my activity %2, auto tune %3 - right-click for options")
                                  .arg(mw->_freeDvReporterEnabledCheck->isChecked() ? "on" : "off",
                                       mw->_freeDvReporterReportActivityCheck->isChecked() ? "on" : "off",
                                       !mw->_freeDvAutoTuneCheck->isChecked() ? "off"
                                           : mw->_freeDvAutoTuneAnyBandCheck->isChecked() ? "on (any band)" : "on (this band)"));
    };
    togglesState->setWordWrap(true);
    connect(_mainWindow->_freeDvAutoTuneCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow] { mw->_freeDvAutoTune.Reset(); });   // ticking it starts afresh
    for (QCheckBox* box : {_mainWindow->_freeDvAutoTuneCheck, _mainWindow->_freeDvAutoTuneAnyBandCheck})
        connect(box, &QCheckBox::toggled, togglesState, showToggles);
    connect(_mainWindow->_freeDvReporterEnabledCheck, &QCheckBox::toggled, togglesState, showToggles);
    connect(_mainWindow->_freeDvReporterReportActivityCheck, &QCheckBox::toggled, togglesState, showToggles);
    showToggles();
    togglesLayout->addWidget(togglesState, 1);
    layout->addWidget(togglesRow);

    _mainWindow->_freeDvReporterStatusLabel = new QLabel(_mainWindow->_freeDvReporterEnabledCheck->isChecked() ? "Connecting..." : "Disabled", central);
    _mainWindow->_freeDvReporterStatusLabel->setWordWrap(true);
    layout->addWidget(_mainWindow->_freeDvReporterStatusLabel);

    // FreeDV's own controls (moved here from Settings > Digital Services > FreeDV, user, 2026-12-17). RestoreFreeDvControls loads them.
    auto* freeDvBox = new QGroupBox("FreeDV", central);
    auto* freeDvForm = new QFormLayout(freeDvBox);
    _mainWindow->_freeDvEnabledCheck = new QCheckBox(freeDvBox);
    freeDvForm->addRow("Enable FreeDV:", _mainWindow->_freeDvEnabledCheck);
    _mainWindow->_freeDvAutoEnableCheck = new QCheckBox(freeDvBox);
    freeDvForm->addRow("Auto Enable for Digital modes (DIGU/DIGL):", _mainWindow->_freeDvAutoEnableCheck);
    _mainWindow->_freeDvModeCombo = new QComboBox(freeDvBox);
    _mainWindow->_freeDvModeCombo->addItem("FreeDV 1600", 0);
    _mainWindow->_freeDvModeCombo->addItem("RADE V1", 1);   // the default: what most stations on qso.freedv.org use
    _mainWindow->_freeDvModeCombo->addItem("RADE V2 (RX only)", 2);   // no encoder yet: listening only
    _mainWindow->_freeDvModeCombo->setCurrentIndex(1);
    freeDvForm->addRow("Mode:", _mainWindow->_freeDvModeCombo);
    _mainWindow->_freeDvTxLevelSpin = new QDoubleSpinBox(freeDvBox);
    _mainWindow->_freeDvTxLevelSpin->setRange(-20.0, 6.0);
    _mainWindow->_freeDvTxLevelSpin->setSuffix(" dB");
    _mainWindow->_freeDvTxLevelSpin->setValue(0.0);
    freeDvForm->addRow("TX Level:", _mainWindow->_freeDvTxLevelSpin);
    auto* modeNote = new QLabel("A change of Mode applies at once. The receive filter is set to suit the mode.", freeDvBox);
    modeNote->setWordWrap(true);
    freeDvForm->addRow(modeNote);
    layout->addWidget(freeDvBox);

    // Live decoder lock and signal-to-noise.
    auto* syncRow = new QWidget(central);
    auto* syncLayout = new QHBoxLayout(syncRow);
    syncLayout->setContentsMargins(0, 0, 0, 0);
    _mainWindow->_freeDvReporterSyncLabel = new QLabel("Sync: —", syncRow);
    _mainWindow->_freeDvReporterSnrLabel = new QLabel("SNR: — dB", syncRow);
    syncLayout->addWidget(_mainWindow->_freeDvReporterSyncLabel);
    syncLayout->addWidget(_mainWindow->_freeDvReporterSnrLabel);
    syncLayout->addStretch();
    layout->addWidget(syncRow);

    // Fixed, deliberately narrow widths for every column but the last
    // (Status stretches to fill whatever's left) - none of these values
    // are long (callsigns/grids are short, frequency is a handful of
    // digits), so Qt's own default 100px-per-column width would waste a
    // lot of this window's space.
    _mainWindow->_freeDvReporterTable = new QTableWidget(0, 6, central);
    _mainWindow->_freeDvReporterTable->setHorizontalHeaderLabels({"Callsign", "Grid", "MHz", "Mode", "Status", "Location"});
    _mainWindow->_freeDvReporterTable->horizontalHeader()->setStretchLastSection(true);
    _mainWindow->_freeDvReporterTable->setColumnWidth(0, 70);
    _mainWindow->_freeDvReporterTable->setColumnWidth(1, 60);
    _mainWindow->_freeDvReporterTable->setColumnWidth(2, 70);
    _mainWindow->_freeDvReporterTable->setColumnWidth(3, 70);
    _mainWindow->_freeDvReporterTable->setColumnWidth(4, 60);
    _mainWindow->_freeDvReporterTable->setColumnWidth(5, 170);
    _mainWindow->_freeDvReporterTable->horizontalHeader()->moveSection(5, 2);   // shown beside the grid square; its column number stays 5
    _mainWindow->_freeDvReporterTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _mainWindow->_freeDvReporterTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    connect(_mainWindow->_freeDvReporterTable, &QTableWidget::cellDoubleClicked, _mainWindow, &MainWindow::OnFreeDvReporterTableDoubleClicked);
    _mainWindow->_freeDvReporterTable->setItemDelegate(new PulseRowDelegate(_mainWindow->_freeDvReporterTable));
    layout->addWidget(_mainWindow->_freeDvReporterTable);
    TableLookSpec lookSpec;   // the drawn looks: one card per station, with what it is doing
    lookSpec.settingsKey = "freeDvReporterWindow/look";
    lookSpec.title = 0;
    lookSpec.subtitle = {4};
    lookSpec.details = {1, 5, 2, 3};
    lookSpec.emptyText = "No stations yet.";
    lookSpec.flashNew = true;   // a station that appears gets an amber edge, as a new row flashes in the table
    _lookBoard = AttachTableLooks(_mainWindow->_freeDvReporterTable, layout, lookSpec);
    _pulseTimer = new QTimer(this);
    _pulseTimer->setInterval(60);
    connect(_pulseTimer, &QTimer::timeout, this, [this] { PulseFreshRows(); });
    auto* tuneNote = new QLabel("Double-click a station to tune to its frequency. Towns: GeoNames (CC BY 4.0); ~ means somewhere in that square.", central);
    tuneNote->setWordWrap(true);
    layout->addWidget(tuneNote);

    setCentralWidget(central);
}

void FreeDvReporterWindow::RestoreFreeDvControls() {
    MainWindow* mw = _mainWindow;
    // Each connect comes before its Persist call: restoring a saved value fires the signal, which must reach the app.
    connect(mw->_freeDvEnabledCheck, &QCheckBox::toggled, mw, &MainWindow::OnFreeDvEnabledToggled);
    PersistCheck(mw->_freeDvEnabledCheck, "freedv/enabled");
    PersistCheck(mw->_freeDvAutoEnableCheck, "freedv/autoEnable");
    // This also fires when the saved Mode is restored just below, and that is wanted: "Enable FreeDV" is restored first, while the box still shows its
    // default, so this is what gives a restored mode its own filter width. SwitchFreeDvMode does nothing then, as the radio is not connected yet.
    connect(mw->_freeDvModeCombo, &QComboBox::currentIndexChanged, mw, [mw] {   // the receive filter follows the mode
        if (mw->_freeDvEnabled.load()) mw->SetDigitalRxSetup(MainWindow::kDigitalRxOwnerFreeDv, true, FreeDvFilterWidthHz(mw->_freeDvModeCombo->currentData().toInt()));
        mw->SwitchFreeDvMode();
    });
    PersistComboData(mw->_freeDvModeCombo, "freedv/mode");
    connect(mw->_freeDvTxLevelSpin, &QDoubleSpinBox::valueChanged, mw, [mw](double db) {
        if (mw->_freeDvEncoder) mw->_freeDvEncoder->SetOutputGain(static_cast<float>(std::pow(10.0, db / 20.0)));
    });
    PersistDoubleSpin(mw->_freeDvTxLevelSpin, "freedv/txLevelDb");
}

namespace {
constexpr int kBirthRole = Qt::UserRole + 1;   // on column 0: when the row's news arrived, 0 = settled
}

void FreeDvReporterWindow::PulseRow(int row) {
    if (auto* first = _mainWindow->_freeDvReporterTable->item(row, 0)) first->setData(kBirthRole, QDateTime::currentMSecsSinceEpoch());
    if (!_pulseTimer->isActive()) _pulseTimer->start();
    PulseFreshRows();
}

void FreeDvReporterWindow::PulseFreshRows() {
    QTableWidget* table = _mainWindow->_freeDvReporterTable;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    bool anyFresh = false;
    for (int r = 0; r < table->rowCount(); ++r) {
        QTableWidgetItem* first = table->item(r, 0);
        if (!first) continue;
        const qint64 born = first->data(kBirthRole).toLongLong();
        if (born == 0) continue;
        QBrush background;
        QBrush foreground;
        const bool fresh = PulseBrushes(now - born, background, foreground);
        anyFresh = anyFresh || fresh;
        for (int c = 0; c < table->columnCount(); ++c) {
            if (QTableWidgetItem* item = table->item(r, c)) {
                item->setBackground(background);
                item->setForeground(foreground);
            }
        }
        if (!fresh) first->setData(kBirthRole, 0);
    }
    if (!anyFresh) _pulseTimer->stop();
}

} // namespace hl2::gui
