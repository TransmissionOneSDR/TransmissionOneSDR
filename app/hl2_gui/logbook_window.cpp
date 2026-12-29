#include "logbook_window.hpp"
#include "rotator_pointing.hpp"
#include "contact_distance.hpp"
#include "window_options_menu.hpp"

#include <algorithm>
#include <array>
#include <cmath>

#include <QAbstractItemView>
#include <QCheckBox>
#include <QCloseEvent>
#include <QShowEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QInputDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QTimeZone>
#include <QTimer>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QShortcut>
#include <QSplitter>
#include <QScrollArea>
#include <QScrollBar>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QWidget>

#include "window_placement.hpp"
#include <limits>

#include "dx_cluster_panel.hpp"
#include "hamqth_service.hpp"
#include "hl2/logbook/adif.hpp"
#include "hl2/logbook/csv.hpp"
#include "hl2/logbook/dxcc_lookup.hpp"
#include "contact_time.hpp"
#include "hl2/logbook/cabrillo.hpp"
#include "hl2/dxcluster/spot_parser.hpp"
#include "main_window.hpp"
#include "hl2/logbook/callsign_finder.hpp"
#include "translation_service.hpp"
#include "maps_window.hpp"
#include "stats_window.hpp"
#include "table_look_board.hpp"
#include "theme.hpp"

using namespace hl2::logbook;

namespace hl2::gui {

namespace {
// ADIF-standard uppercase band names, deliberately independent of this
// app's own radio_constants::kBands (that table drives the VFO tuner's
// per-band edges/defaults; this one only needs to match ADIF/QsoRepository's
// own "11M" band-routing convention).
constexpr std::array<const char*, 12> kLogbookBands = {
    "160M", "80M", "60M", "40M", "30M", "20M", "17M", "15M", "12M", "11M", "10M", "6M"};
constexpr std::array<const char*, 6> kLogbookModes = {"USB", "LSB", "AM", "FM", "CW", "DIGI"};

std::optional<std::string> OptionalIfNotBlank(const QString& text) {
    QString trimmed = text.trimmed();
    if (trimmed.isEmpty()) return std::nullopt;
    return trimmed.toStdString();
}

/// yyyyMMdd -> dd/MM/yyyy (UK display convention) - falls back to the raw
/// value if it doesn't parse.
QString FormatQsoDate(const std::string& yyyymmdd) {
    if (yyyymmdd.size() != 8) return QString::fromStdString(yyyymmdd);
    return QString("%1/%2/%3").arg(yyyymmdd.substr(6, 2).c_str()).arg(yyyymmdd.substr(4, 2).c_str()).arg(yyyymmdd.substr(0, 4).c_str());
}

/// HHMMSS or HHMM -> HH:mm.
QString FormatQsoTime(const std::string& hhmmss) {
    if (hhmmss.size() < 4) return QString::fromStdString(hhmmss);
    return QString("%1:%2").arg(hhmmss.substr(0, 2).c_str()).arg(hhmmss.substr(2, 2).c_str());
}

QString FormatIsoDate(const std::string& yyyymmdd) {
    if (yyyymmdd.size() != 8) return "?";
    return QString("%1-%2-%3").arg(yyyymmdd.substr(0, 4).c_str()).arg(yyyymmdd.substr(4, 2).c_str()).arg(yyyymmdd.substr(6, 2).c_str());
}

QTableWidgetItem* MakeReadOnlyItem(const QString& text) {
    auto* item = new QTableWidgetItem(text);
    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    return item;
}

/// A read-only cell that sorts by a hidden key instead of its text: dates show as dd/MM/yyyy (which sorts by day first as text), and
/// "14.0740" sorts before "7.0740" as text. The key is yyyymmddHHMMSS for dates and the number for frequencies.
class SortKeyItem : public QTableWidgetItem {
public:
    SortKeyItem(const QString& text, double key) : QTableWidgetItem(text), _key(key) { setFlags(flags() & ~Qt::ItemIsEditable); }
    bool operator<(const QTableWidgetItem& other) const override {
        const auto* o = dynamic_cast<const SortKeyItem*>(&other);
        return o ? _key < o->_key : QTableWidgetItem::operator<(other);
    }
private:
    double _key;
};

double QsoDateTimeKey(const std::string& yyyymmdd, const std::string& hhmmss) {
    std::string t = hhmmss;
    while (t.size() < 6) t += '0';
    return std::atof((yyyymmdd + t.substr(0, 6)).c_str());
}
} // namespace

LogbookWindow::LogbookWindow(MainWindow* mainWindow, QWidget* parent)
    : QMainWindow(parent), _mainWindow(mainWindow) {
    EnableWindowOptionsMenu(this, {true, {"Contest mode (automatic serial number)", "Auto-show QSL card"}, {}, true, {}, {}, [this](QMenu& menu) { if (_lookBoard) _lookBoard->AddLookMenu(menu); }});   // right-click options, and the look of the contact list
    // Real %LOCALAPPDATA%\HL2Controller\logbook_{ham,11m}.sqlite3
    // files (folder name kept from earlier versions so existing logs are found) - no directoryOverride, deliberately (see this class's own
    // header remarks). Automated tests must NEVER take this constructor
    // path - see tests/logbook/qso_repository_tests.cpp instead.
    _repo = std::make_unique<QsoRepository>();
    _hamQthService = new HamQthService(this);
    connect(_hamQthService, &HamQthService::LookupSucceeded, this, [this](const QString& callsign, const QString& name, const QString& qth, const QString& grid, const QString& country) {
        if (_callBox->text().trimmed().toUpper() != callsign.toUpper()) return; // Call changed while the lookup was in flight - stale, ignore
        if (!name.isEmpty()) _nameBox->setText(name);
        if (!grid.isEmpty() && _gridSquareBox->text().trimmed().isEmpty()) _gridSquareBox->setText(grid.toUpper());
        QStringList parts;
        if (!qth.isEmpty()) parts << qth;
        if (!country.isEmpty()) parts << country;
        _hamQthStatusLabel->setText(parts.isEmpty() ? "HamQTH: found, no QTH/country on file" : "HamQTH: " + parts.join(", "));
    });
    connect(_hamQthService, &HamQthService::LookupFailed, this, [this](const QString& callsign, const QString& reason) {
        if (_callBox->text().trimmed().toUpper() != callsign.toUpper()) return;
        _hamQthStatusLabel->setText("HamQTH: " + reason);
    });

    BuildUi();
    PrefillDateTime();
    PrefillRstFromLiveMeter();
    RefreshTable();

    QSettings settings;
    if (settings.contains("logbookWindow/geometry")) restoreGeometry(settings.value("logbookWindow/geometry").toByteArray());
    hl2::gui::KeepOnAScreen(this); // 2026-11-22: stays on the screen it was on, see window_placement.hpp

    // Save screen layout, 2026-08-14 - Stats/Maps are independent
    // top-level windows (own QMainWindow, no parent - see MapsWindow's
    // own constructor remarks), so either can still be open even if THIS
    // window was since closed; restoring them here (constructor time,
    // right after BuildUi has wired _statsButton/_mapsButton) is
    // independent of whether MainWindow::RestoreWindowLayout only opened
    // this window because ONE of these two was the one actually left open.
    if (settings.value("statsWindow/shown", false).toBool()) ShowStatsWindow();
    if (settings.value("mapsWindow/shown", false).toBool()) ShowMapsWindow();
}

LogbookWindow::~LogbookWindow() {
    // "shown" persistence for Stats/Maps moved to CloseOwnedWindows(),
    // 2026-09-09 - see that method's own remarks (task_8f6a8f22). Reading
    // isVisible() here was the SAME bug class already fixed for
    // MainWindow/RX2 on 2026-09-01: CloseOwnedWindows() (called from
    // MainWindow::closeEvent, the only real teardown path - this window's
    // own closeEvent never destroys it) already hides both windows before
    // this destructor ever runs, so isVisible() here always read false
    // regardless of what the user actually left open.
}

void LogbookWindow::closeEvent(QCloseEvent* event) {
    QSettings settings;
    settings.setValue("logbookWindow/geometry", saveGeometry());
    // "shown" persisted in LogbookWindow's own destructor (this file,
    // just above), not here - see MainWindow::~MainWindow's own remarks
    // for why (this closeEvent also fires on whole-app quit, not just the
    // user closing this one window).
    event->ignore();
    hide();
}

void LogbookWindow::ConnectDxClusterSavedServers(const std::string& logKey) {
    // See this method's own header remarks - connects whatever log matches the radio's current band. Only on a change: this runs on every
    // retune, and switching resets the entry form (a half-typed QSO) and the callsign box.
    if (_activeLogKey != logKey) SwitchLog(logKey);
    if (_dxClusterPanel) {
        // Real gap found 2026-08-28 (user: "make sure on 11 m cb band
        // that the server only logs in the 11m band server not the ham
        // ones until they are needed") - SwitchLog's own SetActiveLog
        // call deliberately never tears down live connections (correct
        // for a manual tab click), so without this, switching bands back
        // and forth would just accumulate BOTH logs' servers connected
        // at once, never dropping the one that's no longer relevant.
        _dxClusterPanel->DisconnectOtherLogServers(logKey);
        _dxClusterPanel->ConnectAllSavedServers();
    }
}

void LogbookWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    if (event->spontaneous()) return;   // restored from the taskbar
    RefreshTable();
    if (!_editingId.has_value() && _timeAutoFilled && _callBox->text().isEmpty()) PrefillDateTime();
}

void LogbookWindow::CloseOwnedWindows() {
    // Capture real on-screen state HERE, before close() hides either
    // window - see this class's own destructor remarks (task_8f6a8f22,
    // fixed 2026-09-09) for why this must happen before, not after,
    // close() runs. Same pattern as MainWindow::closeEvent's own
    // shown-state capture.
    QSettings settings;
    settings.setValue("statsWindow/shown", _statsWindow && _statsWindow->isVisible());
    settings.setValue("mapsWindow/shown", _mapsWindow && _mapsWindow->isVisible());
    if (_statsWindow) _statsWindow->close();
    if (_mapsWindow) _mapsWindow->close();
}

void LogbookWindow::ReapplyTheme() {
    ReapplyPanelTheme(this);
    if (_statsWindow) _statsWindow->ReapplyTheme();
    ReapplyPanelTheme(_mapsWindow.get());
    if (_mapsWindow) _mapsWindow->RefreshColours();
}

void LogbookWindow::ShowStatsWindow() {
    if (!_statsWindow) _statsWindow = std::make_unique<StatsWindow>(_mainWindow, _repo.get());
    _statsWindow->SetLogKey(_activeLogKey);
    _statsWindow->show();
    _statsWindow->raise();
    _statsWindow->activateWindow();
    QSettings().setValue("statsWindow/shown", true);
}

void LogbookWindow::ShowMapsWindow() {
    if (!_mapsWindow) _mapsWindow = std::make_unique<MapsWindow>(_mainWindow, _repo.get(), _dxClusterPanel);
    _mapsWindow->SetLogKey(_activeLogKey);
    _mapsWindow->show();
    _mapsWindow->raise();
    _mapsWindow->activateWindow();
    QSettings().setValue("mapsWindow/shown", true);
}

void LogbookWindow::BuildUi() {
    setWindowTitle("Transmission One SDR Logbook");
    MarkAsPanel(this);   // floating panels follow RX1's accent colour (see theme.hpp)
    setStyleSheet(PanelStyleSheet());
    // Widened from the original 1150 (form|table only) to fit the new DX
    // Cluster third pane (2026-08-14) without squeezing the entry
    // form/QSO table back down.
    resize(1550, 720);

    auto* central = new QWidget(this);
    auto* rootLayout = new QVBoxLayout(central);

    // Ham/11m toggle + stats line.
    auto* topRow = new QWidget(central);
    auto* topRowLayout = new QHBoxLayout(topRow);
    topRowLayout->setContentsMargins(0, 0, 0, 0);
    _hamLogButton = new QPushButton("Ham Log", topRow);
    _hamLogButton->setCheckable(true);
    _hamLogButton->setChecked(true);
    connect(_hamLogButton, &QPushButton::clicked, this, [this] { SwitchLog("ham"); });
    topRowLayout->addWidget(_hamLogButton);
    _elevenMLogButton = new QPushButton("11m Log", topRow);
    _elevenMLogButton->setCheckable(true);
    connect(_elevenMLogButton, &QPushButton::clicked, this, [this] { SwitchLog("11m"); });
    topRowLayout->addWidget(_elevenMLogButton);

    // Stats Window Phase 1 (2026-08-14, the project plan) -
    // lazily constructed on first click, same as every other floating
    // panel window this app opens on demand.
    _statsButton = new QPushButton("Stats", topRow);
    connect(_statsButton, &QPushButton::clicked, this, [this] { ShowStatsWindow(); });
    topRowLayout->addWidget(_statsButton);

    // Maps Phase 1 (2026-08-14, the project plan) - lazily
    // constructed on first click, exact same pattern as the Stats button
    // above.
    _mapsButton = new QPushButton("Maps", topRow);
    connect(_mapsButton, &QPushButton::clicked, this, [this] { ShowMapsWindow(); });
    topRowLayout->addWidget(_mapsButton);

    // ADIF import/export, 2026-09-06 - the universal QSO interchange
    // format (LoTW/eQSL/Club Log/every other logging program), previously
    // completely missing - this Logbook could only hold QSOs, never move
    // them to or from anywhere else. See hl2/logbook/adif.hpp's own remarks.
    _exportAdifButton = new QPushButton("Export ADIF...", topRow);
    connect(_exportAdifButton, &QPushButton::clicked, this, &LogbookWindow::OnExportAdifClicked);
    topRowLayout->addWidget(_exportAdifButton);
    _importAdifButton = new QPushButton("Import ADIF...", topRow);
    connect(_importAdifButton, &QPushButton::clicked, this, &LogbookWindow::OnImportAdifClicked);
    topRowLayout->addWidget(_importAdifButton);
    auto* exportCsvButton = new QPushButton("Export CSV...", topRow);
    connect(exportCsvButton, &QPushButton::clicked, this, &LogbookWindow::OnExportCsvClicked);
    topRowLayout->addWidget(exportCsvButton);
    auto* importCsvButton = new QPushButton("Import CSV...", topRow);
    connect(importCsvButton, &QPushButton::clicked, this, &LogbookWindow::OnImportCsvClicked);
    topRowLayout->addWidget(importCsvButton);

    // Duplicate scanner, 2026-09-28 (feature-audit gap) - see
    // OnFindDuplicatesClicked's own remarks.
    _findDuplicatesButton = new QPushButton("Find Duplicates...", topRow);
    connect(_findDuplicatesButton, &QPushButton::clicked, this, &LogbookWindow::OnFindDuplicatesClicked);
    topRowLayout->addWidget(_findDuplicatesButton);
    _exportCabrilloButton = new QPushButton("Export Cabrillo...", topRow);
    connect(_exportCabrilloButton, &QPushButton::clicked, this, &LogbookWindow::OnExportCabrilloClicked);
    topRowLayout->addWidget(_exportCabrilloButton);

    // HamQTH login, 2026-09-28 (feature-audit gap) - see HamQthService's
    // own header remarks for why HamQTH over QRZ (free vs paid).
    _hamQthLoginButton = new QPushButton("HamQTH Login...", topRow);
    connect(_hamQthLoginButton, &QPushButton::clicked, this, &LogbookWindow::OnHamQthLoginClicked);
    topRowLayout->addWidget(_hamQthLoginButton);

    topRowLayout->addStretch();
    _statsLine = new QLabel(topRow);
    topRowLayout->addWidget(_statsLine);
    rootLayout->addWidget(topRow);

    auto* splitter = new QSplitter(Qt::Horizontal, central);

    // --- Entry form (left) ---
    auto* formGroup = new QGroupBox(splitter);
    auto* formOuterLayout = new QVBoxLayout(formGroup);
    _entryPanelTitle = new QLabel("New QSO", formGroup);
    _entryPanelTitle->setObjectName("sectionLabel");
    formOuterLayout->addWidget(_entryPanelTitle);

    auto* form = new QFormLayout();
    _callBox = new QLineEdit(formGroup);
    connect(_callBox, &QLineEdit::textChanged, this, [this] {
        CheckCallsignEntry();
        if (_autoQslTimer) _autoQslTimer->start(700);   // the table group (and this timer) is built after the form, hence the null check
    });
    connect(_callBox, &QLineEdit::returnPressed, this, [this] { OnSubmitClicked(); });   // type a call, press Enter
    form->addRow("Call:", _callBox);

    _dateBox = new QLineEdit(formGroup);
    form->addRow("Date (UTC):", _dateBox);
    _timeBox = new QLineEdit(formGroup);
    form->addRow("Time (UTC):", _timeBox);

    // Local-time reference, 2026-09-17 (user: "use are new clocks for the
    // times in the logbook") - logged QSO Date/Time stays UTC-only (the
    // ADIF/LoTW/QSL standard - see this class's own Date/Time field labels),
    // this is a read-only reference label alongside it, not a third data
    // field. Reuses the same "OS's own configured timezone" logic as RX1's
    // header clock (see Rx1Window::UpdateClock's own remarks for why that
    // replaced an earlier longitude-based approximation). Recomputed from
    // whatever's currently in _dateBox/_timeBox - correct whether those got
    // there from PrefillDateTime (new QSO, "now"), LoadIntoForm (editing an
    // existing QSO - shows what local time THAT QSO was, not the current
    // time), or a manual edit.
    _localTimeLabel = new QLabel(formGroup);
    form->addRow("Local:", _localTimeLabel);
    connect(_dateBox, &QLineEdit::textChanged, this, [this] { UpdateLocalTimeLabel(); });
    connect(_dateBox, &QLineEdit::textEdited, this, [this] { _timeAutoFilled = false; });
    connect(_timeBox, &QLineEdit::textEdited, this, [this] { _timeAutoFilled = false; });
    connect(_timeBox, &QLineEdit::textChanged, this, [this] { UpdateLocalTimeLabel(); });
    _freqBox = new QLineEdit(formGroup);
    _freqBox->setPlaceholderText("MHz, e.g. 14.250");
    form->addRow("Freq (MHz):", _freqBox);

    _bandCombo = new QComboBox(formGroup);
    for (const char* band : kLogbookBands) _bandCombo->addItem(band);
    _bandCombo->setCurrentText("20M");
    connect(_bandCombo, &QComboBox::currentTextChanged, this, [this] { CheckCallsignEntry(); });
    form->addRow("Band:", _bandCombo);

    _modeCombo = new QComboBox(formGroup);
    for (const char* mode : kLogbookModes) _modeCombo->addItem(mode);
    _modeCombo->setCurrentText("USB");
    connect(_modeCombo, &QComboBox::currentTextChanged, this, [this] { CheckCallsignEntry(); });
    form->addRow("Mode:", _modeCombo);

    _dupeWindowCombo = new QComboBox(formGroup);
    _dupeWindowCombo->addItem("Today", 0);
    _dupeWindowCombo->addItem("Last 7 days", 7);
    _dupeWindowCombo->addItem("Last 30 days", 30);
    _dupeWindowCombo->addItem("Ever", -1);
    {
        const int index = _dupeWindowCombo->findData(QSettings().value("logbook/dupeWindowDays", 0).toInt());
        if (index >= 0) _dupeWindowCombo->setCurrentIndex(index);
    }
    connect(_dupeWindowCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        QSettings().setValue("logbook/dupeWindowDays", _dupeWindowCombo->currentData().toInt());
        CheckCallsignEntry();
    });
    form->addRow("Dupe check:", _dupeWindowCombo);

    _rstSentBox = new QLineEdit("59", formGroup);
    form->addRow("RST Sent:", _rstSentBox);
    _rstRcvdBox = new QLineEdit(formGroup);
    form->addRow("RST Rcvd:", _rstRcvdBox);

    // Contest exchange: with Contest mode ticked, Sent exch is an automatic serial number (001, 002, ...) that moves on after every logged
    // contact; type what the other station sends in Rcvd exch and press Enter to log. Both are kept with the QSO and used for the Cabrillo export.
    _contestCheck = new QCheckBox("Contest mode (automatic serial number)", formGroup);
    connect(_contestCheck, &QCheckBox::toggled, this, [this](bool on) { OnContestModeToggled(on); });
    form->addRow(_contestCheck);
    _stxBox = new QLineEdit(formGroup);
    form->addRow("Sent exch:", _stxBox);
    _srxBox = new QLineEdit(formGroup);
    connect(_srxBox, &QLineEdit::returnPressed, this, [this] { OnSubmitClicked(); });
    form->addRow("Rcvd exch:", _srxBox);

    // Lookup button, 2026-09-28 (feature-audit gap) - HamQTH callsign
    // lookup, fills Name (and Grid Square if still empty) from _callBox.
    {
        auto* nameRow = new QWidget(formGroup);
        auto* nameLayout = new QHBoxLayout(nameRow);
        nameLayout->setContentsMargins(0, 0, 0, 0);
        _nameBox = new QLineEdit(nameRow);
        nameLayout->addWidget(_nameBox, 1);
        _lookupNameButton = new QPushButton("Lookup", nameRow);
        connect(_lookupNameButton, &QPushButton::clicked, this, &LogbookWindow::OnLookupNameClicked);
        nameLayout->addWidget(_lookupNameButton);
        form->addRow("Name:", nameRow);
    }
    _hamQthStatusLabel = new QLabel(formGroup);
    _hamQthStatusLabel->setWordWrap(true);
    _hamQthStatusLabel->setTextFormat(Qt::PlainText);   // it shows text sent by HamQTH
    _hamQthStatusLabel->setObjectName("captionLabel");
    form->addRow("", _hamQthStatusLabel);
    // Grid square, 2026-09-28 (feature-audit gap: Best DX distance in
    // Stats had no real per-QSO location to work from, only the worked
    // station's looked-up COUNTRY centre) - free text, not validated here;
    // an unparsable value just falls back to the old country-centre
    // estimate (see StatsWindow's own Best DX remarks).
    _gridSquareBox = new QLineEdit(formGroup);
    _gridSquareBox->setPlaceholderText("e.g. IO91 (optional)");
    form->addRow("Grid Square:", _gridSquareBox);
    connect(_gridSquareBox, &QLineEdit::textChanged, this, [this] {
        _gridCall = _callBox->text().trimmed().toUpper();
        UpdateTheirTime();
    });
    _commentBox = new QLineEdit(formGroup);
    form->addRow("Comment:", _commentBox);
    // Dictate note (2026-09-26): hold the button, speak, let go - the words are written into Comment (and a callsign found in them
    // fills Call when that is empty). It only listens to the microphone; the transmitter is never keyed.
    {
        auto* dictateRow = new QWidget(formGroup);
        auto* dictateLayout = new QHBoxLayout(dictateRow);
        dictateLayout->setContentsMargins(0, 0, 0, 0);
        _dictateButton = new QPushButton("Hold to dictate a note", dictateRow);
        _dictateStatus = new QLabel(dictateRow);
        _dictateStatus->setWordWrap(true);
        dictateLayout->addWidget(_dictateButton);
        dictateLayout->addWidget(_dictateStatus, 1);
        form->addRow("Dictate:", dictateRow);
        if (auto* service = _mainWindow ? _mainWindow->TranslationServicePtr() : nullptr) {
            connect(_dictateButton, &QPushButton::pressed, this, [service] { service->BeginNoteDictation(); });
            connect(_dictateButton, &QPushButton::released, this, [service] { service->EndNoteDictation(); });
            connect(service, &TranslationService::NoteStatusChanged, this, [this](const QString& text, bool failed) {
                _dictateStatus->setText(text);
                _dictateStatus->setStyleSheet(failed ? "color: #d9483b;" : QString());
            });
            connect(service, &TranslationService::NoteDictationChanged, this, [this](bool listening) {
                _dictateButton->setText(listening ? "Listening..." : "Hold to dictate a note");
            });
            connect(service, &TranslationService::NoteDictated, this, [this](const QString& text) {
                // The service is shared, so only the window that is in use takes the note.
                if (!isVisible()) return;
                const QString existing = _commentBox->text().trimmed();
                _commentBox->setText(existing.isEmpty() ? text : existing + " " + text);
                if (_callBox->text().trimmed().isEmpty()) {
                    const auto calls = hl2::logbook::FindCallsigns(text.toStdString());
                    if (!calls.empty()) _callBox->setText(QString::fromStdString(calls.front()));
                }
            });
        } else {
            _dictateButton->setEnabled(false);
        }
    }

    // QSL Via combos, 2026-09-28 (feature-audit gap: qsl_sent/qsl_rcvd was
    // a blunt Y/N with no way to tell which channel actually confirmed a
    // contact - different award programs accept different channels). See
    // Qso::qslSentVia's own remarks (qso_repository.hpp) for why this is a
    // free preset list rather than a strict ADIF QSL_VIA enum.
    static constexpr const char* kQslViaOptions[] = {"", "Paper", "LoTW", "eQSL", "Club Log", "Other"};
    auto* qslRow = new QWidget(formGroup);
    auto* qslLayout = new QHBoxLayout(qslRow);
    qslLayout->setContentsMargins(0, 0, 0, 0);
    _qslSentCheck = new QCheckBox("QSL Sent", qslRow);
    qslLayout->addWidget(_qslSentCheck);
    _qslSentViaCombo = new QComboBox(qslRow);
    _qslSentViaCombo->setAccessibleName("QSL sent via");   // picks its tooltip
    _qslSentViaCombo->setEditable(true); // preset list, but not locked to it
    for (const char* opt : kQslViaOptions) _qslSentViaCombo->addItem(opt);
    _qslSentViaCombo->setPlaceholderText("via...");
    qslLayout->addWidget(_qslSentViaCombo);
    qslLayout->addSpacing(12);
    _qslRcvdCheck = new QCheckBox("QSL Rcvd", qslRow);
    qslLayout->addWidget(_qslRcvdCheck);
    _qslRcvdViaCombo = new QComboBox(qslRow);
    _qslRcvdViaCombo->setAccessibleName("QSL received via");   // picks its tooltip
    _qslRcvdViaCombo->setEditable(true);
    for (const char* opt : kQslViaOptions) _qslRcvdViaCombo->addItem(opt);
    _qslRcvdViaCombo->setPlaceholderText("via...");
    qslLayout->addWidget(_qslRcvdViaCombo);
    form->addRow("", qslRow);

    formOuterLayout->addLayout(form);

    // Live DXCC/duplicate hints - synchronous local lookups only, no
    // network calls anywhere in this feature (see CheckCallsignEntry).
    _dxccHint = new QLabel(formGroup);
    _dxccHint->setWordWrap(true);
    formOuterLayout->addWidget(_dxccHint);
    _theirTimeLabel = new QLabel(formGroup);
    _theirTimeLabel->setWordWrap(true);
    _theirTimeLabel->setToolTip("The local time where this callsign is. \"approx.\" or a range: a large country, where the callsign alone does not say which time zone. A grid square narrows it down. Distance and beam heading (short path, from true north) are from your home location in Settings > Display.");
    formOuterLayout->addWidget(_theirTimeLabel);
    auto* theirTimeTimer = new QTimer(this);
    connect(theirTimeTimer, &QTimer::timeout, this, [this] { UpdateTheirTime(false); });   // the clock moves on; a spot clicked since stays on the Contact clock
    theirTimeTimer->start(15'000);
    _dupHint = new QLabel(formGroup);
    _dupHint->setWordWrap(true);
    _dupHint->setStyleSheet(QString("color: %1;").arg(AccentLightColorFor(this).name()));
    formOuterLayout->addWidget(_dupHint);
    _historyHint = new QLabel(formGroup);
    _historyHint->setWordWrap(true);
    formOuterLayout->addWidget(_historyHint);

    auto* buttonRow = new QWidget(formGroup);
    auto* buttonLayout = new QHBoxLayout(buttonRow);
    buttonLayout->setContentsMargins(0, 0, 0, 0);
    _submitButton = new QPushButton("Log QSO", buttonRow);
    connect(_submitButton, &QPushButton::clicked, this, &LogbookWindow::OnSubmitClicked);
    buttonLayout->addWidget(_submitButton);
    _cancelEditButton = new QPushButton("Cancel Edit", buttonRow);
    _cancelEditButton->setVisible(false);
    connect(_cancelEditButton, &QPushButton::clicked, this, &LogbookWindow::CancelEdit);
    buttonLayout->addWidget(_cancelEditButton);
    formOuterLayout->addWidget(buttonRow);
    formOuterLayout->addStretch();

    // The entry form scrolls, so the window can be made shorter than the form (2026-12-22, user: the long windows did not fit).
    auto* formScroll = new QScrollArea(splitter);
    formScroll->setWidgetResizable(true);
    formScroll->setFrameShape(QFrame::NoFrame);
    formScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    formScroll->setWidget(formGroup);
    formScroll->setMinimumWidth(formGroup->minimumSizeHint().width() + formScroll->verticalScrollBar()->sizeHint().width());
    splitter->addWidget(formScroll);

    // --- Table (right) ---
    auto* tableGroup = new QWidget(splitter);
    auto* tableLayout = new QVBoxLayout(tableGroup);
    tableLayout->setContentsMargins(0, 0, 0, 0);

    _searchBox = new QLineEdit(tableGroup);
    _searchBox->setAccessibleName("Logbook search");   // picks its tooltip
    _searchBox->setPlaceholderText("Search call or country...");
    _searchDebounceTimer = new QTimer(this);
    _searchDebounceTimer->setSingleShot(true);
    connect(_searchDebounceTimer, &QTimer::timeout, this, [this] { RefreshTable(); });
    connect(_searchBox, &QLineEdit::textChanged, this, [this] { _searchDebounceTimer->start(250); });
    auto* searchRow = new QHBoxLayout();
    searchRow->addWidget(_searchBox, 1);
    _showQslButton = new QPushButton("QSL card", tableGroup);
    _showQslButton->setEnabled(false);
    connect(_showQslButton, &QPushButton::clicked, this, [this] {
        const auto selected = _logTable->selectedItems();
        if (!selected.isEmpty()) ShowQslCardForRow(selected.first()->row());
    });
    searchRow->addWidget(_showQslButton);
    // Auto-show (2026-11-06, user: "when we enter a call sign... can this be done automatically"): once a callsign typed into the entry form looks complete and
    // the typing pauses, the QSL Cards window opens on that station's card (without taking the keyboard, and only if a card exists).
    _autoQslCheck = new QCheckBox("Auto-show QSL card", tableGroup);
    _autoQslCheck->setChecked(QSettings().value("logbook/autoShowQsl", false).toBool());
    connect(_autoQslCheck, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue("logbook/autoShowQsl", on);
        if (on) _autoQslTimer->start(100);   // show the card of a call already typed
    });
    _autoQslTimer = new QTimer(this);
    _autoQslTimer->setSingleShot(true);
    connect(_autoQslTimer, &QTimer::timeout, this, [this] {
        if (!_mainWindow || !_autoQslCheck->isChecked()) return;
        const QString call = _callBox->text().trimmed().toUpper();
        // A plausible callsign: 3+ characters with at least one digit and one letter (a half-typed "G4" or "DL" is not worth a look).
        if (call.size() < 3) return;
        bool digit = false, letter = false;
        for (const QChar c : call) {
            digit = digit || c.isDigit();
            letter = letter || c.isLetter();
        }
        if (digit && letter) _mainWindow->ShowQslCardAutomatically(call);
    });
    tableLayout->addLayout(searchRow);
    tableLayout->addWidget(_autoQslCheck);   // its own line, so the search box has room
    tableGroup->setMinimumWidth(460);        // the DX cluster pane must not squeeze the contact list to three columns

    _logTable = new QTableWidget(0, 14, tableGroup);
    _logTable->setHorizontalHeaderLabels(
        {"Date", "Time", "Call", "Band", "Mode", "Freq (MHz)", "RST S", "RST R", "Name", "DXCC", "Distance", "QSL S", "QSL R", "Comment"});
    _logTable->horizontalHeaderItem(10)->setToolTip("From your home location (Settings > Display). ~ means no grid square was logged, so it is to the centre of the country.");
    _logTable->verticalHeader()->setVisible(false);
    _logTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _logTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    _logTable->setSelectionMode(QAbstractItemView::SingleSelection);
    _logTable->setSortingEnabled(true);
    _logTable->horizontalHeader()->setStretchLastSection(true);
    connect(_logTable, &QTableWidget::cellDoubleClicked, this, &LogbookWindow::OnTableDoubleClicked);
    connect(_logTable, &QTableWidget::itemSelectionChanged, this, [this] { _showQslButton->setEnabled(!_logTable->selectedItems().isEmpty()); });
    _logTable->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(_logTable, &QWidget::customContextMenuRequested, this, &LogbookWindow::OnTableContextMenu);
    tableLayout->addWidget(_logTable);
    {   // the drawn looks of the contact list: a click selects, a double-click edits as in the table; sorting, deleting and the row menu are in the Classic table
        TableLookSpec lookSpec;
        lookSpec.settingsKey = "logbookWindow/look";
        lookSpec.title = 2;
        lookSpec.subtitle = {9, 8};
        lookSpec.details = {0, 1, 3, 4, 6, 7, 10};
        lookSpec.emptyText = "No contacts logged yet.";
        _lookBoard = AttachTableLooks(_logTable, tableLayout, lookSpec);
    }

    // Delete key removes the selected row, after confirmation.
    // WidgetShortcut context so this
    // only fires while the table itself has focus, not app-wide (unlike
    // VfoFavoritesWindow's own global Ctrl+Alt+<N> hotkeys).
    _deleteShortcut = new QShortcut(QKeySequence(Qt::Key_Delete), _logTable);
    _deleteShortcut->setContext(Qt::WidgetShortcut);
    connect(_deleteShortcut, &QShortcut::activated, this, &LogbookWindow::DeleteSelectedRow);

    splitter->addWidget(tableGroup);

    // --- DX Cluster (third pane, 2026-08-14, the project plan) ---
    // Shares THIS window's own _repo (not a second QsoRepository instance)
    // - see DxClusterPanel's own header remarks. Embedded directly in the
    // same horizontal QSplitter, docked beside the logbook table rather
    // than a new floating window.
    _dxClusterPanel = new DxClusterPanel(_mainWindow, _repo.get(), splitter);
    splitter->addWidget(_dxClusterPanel);

    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setStretchFactor(2, 0);
    splitter->setSizes({360, 700, 480});

    rootLayout->addWidget(splitter, 1);

    setCentralWidget(central);
}

void LogbookWindow::SwitchLog(const std::string& logKey) {
    _activeLogKey = logKey;
    _hamLogButton->setChecked(logKey == "ham");
    _elevenMLogButton->setChecked(logKey == "11m");
    // Real data-quality bug found in review, 2026-08-14 - InsertQso always
    // routes by _activeLogKey (this is intentional, not a deviation), so
    // switching tabs never mis-FILES a QSO into the wrong database. But the form's
    // own Band field was left wherever it last was (default "20M"), so a
    // QSO logged right after switching to the 11m tab would land correctly
    // in logbook_11m.sqlite3 but carry a stored band value of "20M" - a
    // real inaccuracy in the saved row, not just a display glitch. Band
    // now follows the active tab so what's stored matches where it's
    // filed.
    _bandCombo->setCurrentText(logKey == "11m" ? "11M" : "20M");
    CancelEdit();
    RefreshTable();

    // DX Cluster's own callsign field/saved server list is scoped to
    // whichever log is active (most cluster nodes reject a CB-format
    // callsign at a ham-only node) - existing live connections are NOT
    // torn down by this, see DxClusterPanel::SetActiveLog's own
    // remarks.
    if (_dxClusterPanel) _dxClusterPanel->SetActiveLog(logKey);

    // Real gap found 2026-08-28 (while adding ham/11m spot-band scoping
    // to the Maps window's Coverage/Globe tabs) - ShowMapsWindow only
    // ever pushes _activeLogKey into _mapsWindow at the moment the Maps
    // button is clicked; if Maps is already open when the user switches
    // logs here, its worked-QSO dots and live-spot band filter would
    // silently stay on the OLD log until Maps is closed and reopened.
    if (_mapsWindow) _mapsWindow->SetLogKey(logKey);
    if (_statsWindow && _statsWindow->isVisible()) _statsWindow->SetLogKey(logKey);
}

void LogbookWindow::PrefillDateTime() {
    _timeAutoFilled = true;
    QDateTime now = QDateTime::currentDateTimeUtc();
    _dateBox->setText(now.toString("yyyy-MM-dd"));
    _timeBox->setText(now.toString("HH:mm"));
    UpdateLocalTimeLabel();
}

void LogbookWindow::UpdateLocalTimeLabel() {
    QDateTime utc = QDateTime::fromString(_dateBox->text() + " " + _timeBox->text(), "yyyy-MM-dd HH:mm");
    if (!utc.isValid()) {
        _localTimeLabel->setText("--:--");
        return;
    }
    utc.setTimeZone(QTimeZone::UTC);
    _localTimeLabel->setText(utc.toLocalTime().toString("yyyy-MM-dd HH:mm"));
}

void LogbookWindow::PrefillRstFromLiveMeter() {
    // Read-only call into MainWindow's own already-live S-meter state
    // (CurrentSignalPercent, 0-100% mapped from the real dBFS S-meter
    // value) - no new S-meter read logic here, no TX-chain/RX-DSP touch
    // at all, matching this session's "TX audio is frozen" + "read-only
    // call into existing code, not a modification" rules. Silently does
    // nothing while disconnected (writing a fake reading would be actively
    // misleading in a real QSO log).
    if (!_mainWindow->IsRadioConnected()) return;
    int percent = _mainWindow->CurrentSignalPercent();
    int sUnit = std::clamp(static_cast<int>(std::lround(percent / 100.0 * 9.0)), 1, 9);
    QString rst = QString("5%1").arg(sUnit);
    if (_modeCombo->currentText() == "CW") rst += "9";
    _rstRcvdBox->setText(rst);
}

void LogbookWindow::UpdateTheirTime(bool note) {
    if (!_theirTimeLabel) return;
    const QString call = _callBox->text().trimmed();
    const QDateTime now = QDateTime::currentDateTimeUtc();
    // A grid left over from another station must not set this one's time.
    const QString grid = _gridSquareBox && GridBelongsTo(_gridCall, call) ? _gridSquareBox->text() : QString();
    const auto contact = call.size() < 3 ? std::nullopt : FindContactTime(call, _bandCombo->currentText(), grid, now);
    QStringList lines;
    if (contact) lines << ContactTimeLine(*contact, now);
    if (const auto distance = FindContactDistance(call.size() < 3 ? QString() : call, _bandCombo->currentText(), grid))
        lines << DistanceLine(*distance);
    else if (contact && !ReadHomeLocation())
        lines << QStringLiteral("Distance: set your home location in Settings > Display.");
    _theirTimeLabel->setText(lines.join('\n'));
    if (contact && note) SetLastContact(call, _bandCombo->currentText(), grid);
}

void LogbookWindow::CheckCallsignEntry() {
    std::string call = _callBox->text().trimmed().toStdString();
    // Name / Grid that an earlier call filled in from history are taken out again before a new call is looked at.
    if (_historyAutofilled) {
        if (_nameBox->text() == _historyName) _nameBox->clear();
        if (_gridSquareBox->text() == _historyGrid) _gridSquareBox->clear();
        _historyAutofilled = false;
    }
    if (call.empty()) {
        _dxccHint->clear();
        _dupHint->clear();
        UpdateTheirTime();
        if (_historyHint) _historyHint->clear();
        return;
    }

    std::string band = _bandCombo->currentText().toStdString();
    const std::string modeText = _modeCombo->currentText().toStdString();
    UpdateTheirTime();
    auto country = LookupCountry(call, band);
    if (country.has_value()) {
        const QString countryName = QString::fromStdString(*country);
        auto wb = _repo->WorkedBefore(_activeLogKey, country, band);
        if (wb.worked) {
            // Worked on this band before - but is it new on this mode?
            auto onMode = _repo->WorkedBeforeOnBandMode(_activeLogKey, country, band, modeText);
            if (!onMode.worked) {
                _dxccHint->setText(QString("%1 — NEW MODE (%2) on this band; worked %3x here")
                                        .arg(countryName, QString::fromStdString(modeText)).arg(wb.count));
            } else {
                _dxccHint->setText(QString("%1 — worked before (%2x, first %3)")
                                        .arg(countryName)
                                        .arg(wb.count)
                                        .arg(FormatIsoDate(wb.firstDate.value_or(""))));
            }
        } else {
            const bool anyBand = _repo->WorkedBefore(_activeLogKey, country, std::nullopt).worked;
            const char* what = _activeLogKey == "11m" ? "country" : "entity";
            _dxccHint->setText(anyBand ? QString("%1 — NEW BAND (%2) for this %3").arg(countryName, QString::fromStdString(band), what)
                                       : QString("%1 — NEW %2 (never worked on any band)").arg(countryName, QString(what).toUpper()));
        }
    } else {
        _dxccHint->clear();
    }

    // Call history: what the log already knows about this exact station. Name / Grid are filled in only into empty boxes of a new QSO.
    if (_historyHint) {
        _historyHint->clear();
        if (!_editingId.has_value()) {
            if (auto last = _repo->LastQsoWithCall(_activeLogKey, call)) {
                QStringList bits;
                bits << FormatIsoDate(last->qsoDate);
                if (last->band) bits << QString::fromStdString(*last->band);
                if (last->mode) bits << QString::fromStdString(*last->mode);
                if (last->name) bits << QString::fromStdString(*last->name);
                if (last->gridSquare) bits << QString::fromStdString(*last->gridSquare);
                _historyHint->setText("Last worked: " + bits.join("  "));
                bool filled = false;
                if (last->name && _nameBox->text().isEmpty()) { _historyName = QString::fromStdString(*last->name); _nameBox->setText(_historyName); filled = true; }
                if (last->gridSquare && _gridSquareBox->text().isEmpty()) { _historyGrid = QString::fromStdString(*last->gridSquare); _gridSquareBox->setText(_historyGrid); filled = true; }
                _historyAutofilled = filled;
            }
        }
    }

    std::optional<std::string> sinceDate;   // nullopt = ever
    const int windowDays = _dupeWindowCombo ? _dupeWindowCombo->currentData().toInt() : 0;
    if (windowDays >= 0) sinceDate = QDateTime::currentDateTimeUtc().addDays(-windowDays).toString("yyyyMMdd").toStdString();
    auto dup = _repo->CheckDuplicateSince(_activeLogKey, call, band, _modeCombo->currentText().toStdString(), sinceDate, _editingId);
    if (dup.has_value()) {
        _dupHint->setText(QString("DUPE - already logged %1 at %2 UTC (%3)")
                               .arg(FormatIsoDate(dup->qsoDate))
                               .arg(FormatQsoTime(dup->timeOn))
                               .arg(dup->mode.has_value() ? QString::fromStdString(*dup->mode) : ""));
    } else {
        _dupHint->clear();
    }
}

void LogbookWindow::PrefillForSpot(const QString& call) {
    QuickEntry(/*bringToFront=*/false);
    const QString spotted = call.trimmed().toUpper();
    if (_gridCall != spotted) _gridSquareBox->clear();   // another station's grid must not be logged with this contact
    _callBox->setText(spotted);
}

void LogbookWindow::QuickEntry(bool bringToFront) {
    if (_editingId.has_value()) CancelEdit();
    PrefillDateTime();
    if (_mainWindow->IsRadioConnected()) {
        const double mhz = _mainWindow->CurrentFrequencyMhz();
        if (mhz > 0.0) {
            _freqBox->setText(QString::number(mhz, 'f', 4));
            const QString band = QString::fromStdString(hl2::dxcluster::SpotParser::FreqToBand(mhz * 1000.0));
            const int bandIndex = _bandCombo->findText(band);
            if (bandIndex >= 0) _bandCombo->setCurrentIndex(bandIndex);
        }
        QString mode;
        switch (_mainWindow->CurrentRxMode()) {
            case hl2::wdsp::RxMode::Lsb: mode = "LSB"; break;
            case hl2::wdsp::RxMode::Usb: mode = "USB"; break;
            case hl2::wdsp::RxMode::CwL:
            case hl2::wdsp::RxMode::CwU: mode = "CW"; break;
            case hl2::wdsp::RxMode::Fm: mode = "FM"; break;
            case hl2::wdsp::RxMode::Am:
            case hl2::wdsp::RxMode::Sam: mode = "AM"; break;
            case hl2::wdsp::RxMode::DigU:
            case hl2::wdsp::RxMode::DigL: mode = "DIGI"; break;
            default: break;
        }
        if (!mode.isEmpty()) _modeCombo->setCurrentText(mode);
    }
    PrefillRstFromLiveMeter();
    _callBox->clear();
    if (!bringToFront) return;
    show();
    raise();
    activateWindow();
    _callBox->setFocus();
}

void LogbookWindow::PrefillCallsign(const QString& callsign, const QString& note) {
    PrefillDateTime();
    PrefillRstFromLiveMeter();
    _callBox->setText(callsign.trimmed().toUpper());
    if (!note.isEmpty()) _commentBox->setText(note);
    show();
    raise();
    activateWindow();
    _callBox->setFocus();
}

void LogbookWindow::OnSubmitClicked() {
    QString callText = _callBox->text().trimmed().toUpper();
    if (callText.isEmpty()) return;
    // A new contact takes the time it is logged, unless the operator typed their own date or time.
    if (!_editingId.has_value() && _timeAutoFilled) PrefillDateTime();
    std::string call = callText.toStdString();
    std::string band = _bandCombo->currentText().toStdString();

    Qso q;
    q.call = call;
    q.qsoDate = _dateBox->text().remove('-').toStdString();
    q.timeOn = _timeBox->text().remove(':').toStdString() + "00";
    // A mistyped date or time must not be saved as typed (it would sort and export wrongly): both are checked first.
    if (!QDate::fromString(QString::fromStdString(q.qsoDate), "yyyyMMdd").isValid() ||
        !QTime::fromString(QString::fromStdString(q.timeOn), "HHmmss").isValid()) {
        QMessageBox::warning(this, "Log QSO", "The date must be like 2026-11-09 and the time like 14:30 (UTC). Please correct them and try again.");
        return;
    }
    bool freqOk = false;
    double mhz = _freqBox->text().toDouble(&freqOk);
    if (freqOk) q.freqKhz = std::round(mhz * 1000.0 * 10.0) / 10.0;
    q.band = band;
    q.mode = _modeCombo->currentText().toStdString();
    q.rstSent = _rstSentBox->text().toStdString();
    q.rstRcvd = _rstRcvdBox->text().toStdString();
    q.stxString = OptionalIfNotBlank(_stxBox->text().trimmed());
    q.srxString = OptionalIfNotBlank(_srxBox->text().trimmed());
    q.dxccName = LookupCountry(call, band);
    q.name = OptionalIfNotBlank(_nameBox->text());
    q.gridSquare = OptionalIfNotBlank(_gridSquareBox->text().trimmed().toUpper());
    q.comment = OptionalIfNotBlank(_commentBox->text());
    q.qslSent = _qslSentCheck->isChecked() ? "Y" : "N";
    q.qslSentVia = OptionalIfNotBlank(_qslSentViaCombo->currentText());
    q.qslRcvd = _qslRcvdCheck->isChecked() ? "Y" : "N";
    q.qslRcvdVia = OptionalIfNotBlank(_qslRcvdViaCombo->currentText());

    if (_editingId.has_value()) {
        _repo->UpdateQso(_activeLogKey, *_editingId, q);
        CancelEdit();
    } else {
        _repo->InsertQso(_activeLogKey, q);
        _mainWindow->NoteQsoLogged(QString::fromStdString(q.call), QString::fromStdString(q.band.value_or("")), QString::fromStdString(q.mode.value_or("")));
        _mainWindow->UploadQsoToServices(q);
        _callBox->clear();
        _srxBox->clear();
        if (_contestCheck->isChecked()) AdvanceContestSerial();
        _nameBox->clear();
        _gridSquareBox->clear();
        _commentBox->clear();
        _qslSentCheck->setChecked(false);
        _qslSentViaCombo->setCurrentIndex(0);
        _qslRcvdCheck->setChecked(false);
        _qslRcvdViaCombo->setCurrentIndex(0);
        _dxccHint->clear();
        _dupHint->clear();
        PrefillDateTime();
        PrefillRstFromLiveMeter();
    }
    RefreshTable();
    RefreshLogViews();
}

void LogbookWindow::StartEditQso(const Qso& q) {
    _editingId = q.id;
    _callBox->setText(QString::fromStdString(q.call));
    _dateBox->setText(FormatIsoDate(q.qsoDate));
    _timeBox->setText(FormatQsoTime(q.timeOn));
    _freqBox->setText(q.freqKhz.has_value() ? QString::number(*q.freqKhz / 1000.0, 'f', 4) : "");
    if (q.band.has_value()) _bandCombo->setCurrentText(QString::fromStdString(*q.band));
    if (q.mode.has_value()) _modeCombo->setCurrentText(QString::fromStdString(*q.mode));
    _rstSentBox->setText(q.rstSent.has_value() ? QString::fromStdString(*q.rstSent) : "");
    _rstRcvdBox->setText(q.rstRcvd.has_value() ? QString::fromStdString(*q.rstRcvd) : "");
    _stxBox->setText(q.stxString.has_value() ? QString::fromStdString(*q.stxString) : "");
    _srxBox->setText(q.srxString.has_value() ? QString::fromStdString(*q.srxString) : "");
    _nameBox->setText(q.name.has_value() ? QString::fromStdString(*q.name) : "");
    _gridSquareBox->setText(q.gridSquare.has_value() ? QString::fromStdString(*q.gridSquare) : "");
    _commentBox->setText(q.comment.has_value() ? QString::fromStdString(*q.comment) : "");
    _qslSentCheck->setChecked(q.qslSent == "Y");
    _qslSentViaCombo->setCurrentText(q.qslSentVia.has_value() ? QString::fromStdString(*q.qslSentVia) : "");
    _qslRcvdCheck->setChecked(q.qslRcvd == "Y");
    _qslRcvdViaCombo->setCurrentText(q.qslRcvdVia.has_value() ? QString::fromStdString(*q.qslRcvdVia) : "");
    _entryPanelTitle->setText(QString("Editing QSO #%1").arg(q.id));
    _submitButton->setText("Update QSO");
    _cancelEditButton->setVisible(true);
    CheckCallsignEntry();
}

void LogbookWindow::CancelEdit() {
    _editingId = std::nullopt;
    _entryPanelTitle->setText("New QSO");
    _submitButton->setText("Log QSO");
    _cancelEditButton->setVisible(false);
    _callBox->clear();
    _nameBox->clear();
    _gridSquareBox->clear();
    _commentBox->clear();
    _qslSentCheck->setChecked(false);
    _qslSentViaCombo->setCurrentIndex(0);
    _qslRcvdCheck->setChecked(false);
    _qslRcvdViaCombo->setCurrentIndex(0);
    _dxccHint->clear();
    _dupHint->clear();
    _srxBox->clear();
    if (_contestCheck->isChecked()) OnContestModeToggled(true);   // back to the next serial number
    else _stxBox->clear();
    PrefillDateTime();
}

void LogbookWindow::OnTableDoubleClicked(int row, int /*column*/) {
    QTableWidgetItem* idItem = _logTable->item(row, 0);
    if (!idItem) return;
    int64_t id = idItem->data(Qt::UserRole).toLongLong();
    auto q = _repo->GetQsoById(_activeLogKey, id);
    if (q.has_value()) StartEditQso(*q);
}

void LogbookWindow::ShowQslCardForRow(int row) {
    QTableWidgetItem* idItem = _logTable->item(row, 0);
    QTableWidgetItem* callItem = _logTable->item(row, 2);
    if (!idItem || !callItem || !_mainWindow) return;
    const auto q = _repo->GetQsoById(_activeLogKey, idItem->data(Qt::UserRole).toLongLong());
    _mainWindow->ShowQslCardsForCall(callItem->text(), q.has_value() ? QString::fromStdString(q->qsoDate) : QString());
}

void LogbookWindow::OnTableContextMenu(const QPoint& pos) {
    const QTableWidgetItem* item = _logTable->itemAt(pos);
    if (!item) return;
    const int row = item->row();
    _logTable->selectRow(row);
    QMenu menu(this);
    QAction* card = menu.addAction("Show QSL card");
    QAction* edit = menu.addAction("Edit this contact");
    PointSpec spec;
    if (const QTableWidgetItem* call = _logTable->item(row, 2)) {
        spec.call = call->text();
        spec.grid = call->data(Qt::UserRole).toString();
    }
    if (const QTableWidgetItem* band = _logTable->item(row, 3)) spec.band = band->text().toUpper();
    AddPointAntennaActions(menu, spec);
    QAction* chosen = menu.exec(_logTable->viewport()->mapToGlobal(pos));
    if (chosen == card) ShowQslCardForRow(row);
    else if (chosen == edit) OnTableDoubleClicked(row, 0);
}

void LogbookWindow::DeleteSelectedRow() {
    auto selected = _logTable->selectedItems();
    if (selected.isEmpty()) return;
    int row = selected.first()->row();
    QTableWidgetItem* idItem = _logTable->item(row, 0);
    QTableWidgetItem* callItem = _logTable->item(row, 2);
    if (!idItem || !callItem) return;
    int64_t id = idItem->data(Qt::UserRole).toLongLong();

    auto confirm = QMessageBox::question(this, "Delete QSO", QString("Delete QSO with %1?").arg(callItem->text()),
                                          QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (confirm != QMessageBox::Yes) return;

    _repo->DeleteQso(_activeLogKey, id);
    if (_editingId.has_value() && *_editingId == id) CancelEdit();
    RefreshTable();
    RefreshLogViews();
}

void LogbookWindow::OnContestModeToggled(bool on) {
    if (!on) return;
    const int next = QSettings().value("logbook/contestNextSerial", 1).toInt();
    _stxBox->setText(QString("%1").arg(next, 3, 10, QChar('0')));
}

void LogbookWindow::AdvanceContestSerial() {
    // Carry on from whatever is in Sent exch (the operator may have typed a different number), not just from the stored counter.
    QString digits;
    for (QChar c : _stxBox->text()) if (c.isDigit()) digits += c;
    const int current = digits.isEmpty() ? QSettings().value("logbook/contestNextSerial", 1).toInt() : digits.toInt();
    const int next = current + 1;
    QSettings().setValue("logbook/contestNextSerial", next);
    _stxBox->setText(QString("%1").arg(next, 3, 10, QChar('0')));
}

void LogbookWindow::OnExportCabrilloClicked() {
    bool ok = false;
    const QString contest = QInputDialog::getText(this, "Export Cabrillo", "Contest name as the sponsor writes it (for example CQ-WW-SSB):",
                                                  QLineEdit::Normal, QSettings().value("logbook/cabrilloContest").toString(), &ok).trimmed();
    if (!ok || contest.isEmpty()) return;
    const QString call = QInputDialog::getText(this, "Export Cabrillo", "Your callsign:", QLineEdit::Normal,
                                               QSettings().value("ft8/myCall").toString(), &ok).trimmed();
    if (!ok || call.isEmpty()) return;
    const QString since = QInputDialog::getText(this, "Export Cabrillo",
                                                "Include contacts logged on or after this UTC date (YYYYMMDD):",
                                                QLineEdit::Normal, QDateTime::currentDateTimeUtc().addDays(-2).toString("yyyyMMdd"), &ok).trimmed();
    if (!ok) return;
    QSettings().setValue("logbook/cabrilloContest", contest);

    auto all = _repo->ListQso(_activeLogKey, "", std::numeric_limits<int>::max());
    std::vector<Qso> rows;
    for (auto it = all.rbegin(); it != all.rend(); ++it) {   // oldest first
        if (!it->stxString.has_value() && !it->srxString.has_value()) continue;   // only contest contacts
        if (!since.isEmpty() && QString::fromStdString(it->qsoDate) < since) continue;
        rows.push_back(*it);
    }
    if (rows.empty()) {
        QMessageBox::information(this, "Export Cabrillo", "No contacts with a contest exchange (Sent / Rcvd exch) were found since that date.");
        return;
    }
    hl2::logbook::CabrilloHeader header;
    header.callsign = call.toStdString();
    header.contest = contest.toStdString();
    const QString path = QFileDialog::getSaveFileName(this, "Export Cabrillo", contest + ".log", "Cabrillo logs (*.log *.cbr)");
    if (path.isEmpty()) return;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "Export Cabrillo", "Could not open that file for writing.");
        return;
    }
    const std::string text = hl2::logbook::ExportCabrillo(rows, header);
    file.write(text.data(), static_cast<qint64>(text.size()));
    file.close();
    QMessageBox::information(this, "Export Cabrillo", QString("Exported %1 contacts. Check the header lines (category, power) against the contest rules before you send it.").arg(rows.size()));
}

void LogbookWindow::OnExportAdifClicked() {
    // Full log, not just whatever the search box currently filters to - an
    // export/backup action should never silently drop rows because the
    // user happened to leave a search term typed in. ListQso's own default
    // limit (500) exists to keep the live table snappy, not as a real cap -
    // std::numeric_limits<int>::max() as the limit gets everything.
    auto rows = _repo->ListQso(_activeLogKey, "", std::numeric_limits<int>::max());
    if (rows.empty()) {
        QMessageBox::information(this, "Export ADIF", "No QSOs to export in this log.");
        return;
    }

    QString suggested = QString("%1_log.adi").arg(QString::fromStdString(_activeLogKey));
    QString path = QFileDialog::getSaveFileName(this, "Export ADIF", suggested, "ADIF Files (*.adi *.adif)");
    if (path.isEmpty()) return;

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, "Export ADIF", "Could not open that file for writing.");
        return;
    }
    std::string adifText = ExportAdif(rows);
    file.write(adifText.data(), static_cast<qint64>(adifText.size()));
    file.close();
    QMessageBox::information(this, "Export ADIF", QString("Exported %1 QSOs.").arg(rows.size()));
}

void LogbookWindow::OnImportAdifClicked() {
    QString path = QFileDialog::getOpenFileName(this, "Import ADIF", QString(), "ADIF Files (*.adi *.adif);;All Files (*)");
    if (path.isEmpty()) return;

    QFile file(path);
    // Deliberately NOT QIODevice::Text - that flag makes Qt silently
    // translate CRLF to LF on Windows, which would shift byte offsets
    // inside length-prefixed ADIF field values (real .adi files from other
    // Windows logging programs commonly use CRLF). ImportAdif parses by
    // exact byte length, so this needs the file's literal on-disk bytes.
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, "Import ADIF", "Could not open that file for reading.");
        return;
    }
    QByteArray bytes = file.readAll();
    file.close();

    // ADIF field lengths are byte counts (per spec) - keep this a raw
    // byte-for-byte std::string rather than routing through QString, so
    // ImportAdif's own length-prefixed field parsing stays correct even for
    // a file with non-ASCII bytes in a COMMENT/NAME field.
    std::vector<Qso> parsed = ImportAdif(std::string(bytes.constData(), static_cast<size_t>(bytes.size())));
    if (parsed.empty()) {
        QMessageBox::information(this, "Import ADIF", "No valid QSO records found in that file.");
        return;
    }

    // Routed per-row by the record's OWN band (LogKeyForBand), not blindly
    // into whichever tab happens to be open here - a real ADIF log from
    // another program will often mix ham bands with 11m entries in one
    // file, and each has to land in its own database (same "log follows
    // the actual band" rule QsoRepository's own header already documents).
    // Rows already present (same call, date, time and band) are skipped, as the CSV import does, so importing the same file twice is safe.
    int added = 0, duplicates = 0;
    for (const Qso& q : parsed) {
        const std::string key = QsoRepository::LogKeyForBand(q.band);
        bool exists = false;
        for (const Qso& e : _repo->ListQso(key, q.call, std::numeric_limits<int>::max())) {
            if (e.call == q.call && e.qsoDate == q.qsoDate && e.timeOn == q.timeOn && e.band == q.band) { exists = true; break; }
        }
        if (exists) { ++duplicates; continue; }
        _repo->InsertQso(key, q);
        ++added;
    }

    RefreshTable();
    RefreshLogViews();
    QString msg = QString("Imported %1 QSOs.").arg(added);
    if (duplicates > 0) msg += QString("\n%1 already in the log (skipped).").arg(duplicates);
    QMessageBox::information(this, "Import ADIF", msg);
}

void LogbookWindow::OnExportCsvClicked() {
    auto rows = _repo->ListQso(_activeLogKey, "", std::numeric_limits<int>::max());
    if (rows.empty()) {
        QMessageBox::information(this, "Export CSV", "No QSOs to export in this log.");
        return;
    }
    QString suggested = QString("%1_log.csv").arg(QString::fromStdString(_activeLogKey));
    QString path = QFileDialog::getSaveFileName(this, "Export CSV", suggested, "CSV Files (*.csv)");
    if (path.isEmpty()) return;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, "Export CSV", "Could not open that file for writing.");
        return;
    }
    const std::string text = hl2::logbook::ExportCsv(rows);
    file.write(text.data(), static_cast<qint64>(text.size()));
    file.close();
    QMessageBox::information(this, "Export CSV", QString("Exported %1 QSOs.").arg(rows.size()));
}

void LogbookWindow::OnImportCsvClicked() {
    QString path = QFileDialog::getOpenFileName(this, "Import CSV", QString(), "CSV Files (*.csv *.txt);;All Files (*)");
    if (path.isEmpty()) return;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, "Import CSV", "Could not open that file for reading.");
        return;
    }
    QByteArray bytes = file.readAll();
    file.close();

    hl2::logbook::CsvImportResult result = hl2::logbook::ImportCsv(std::string(bytes.constData(), static_cast<size_t>(bytes.size())));
    if (result.qsos.empty()) {
        QMessageBox::information(this, "Import CSV", QString::fromStdString(result.problem));
        return;
    }

    // Same per-row routing as the ADIF import: 11M rows go to the CB log,
    // everything else to the ham log. Rows already present (same call, date,
    // time and band) are skipped so importing the same file twice is safe.
    int added = 0, duplicates = 0;
    for (const Qso& q : result.qsos) {
        const std::string key = QsoRepository::LogKeyForBand(q.band);
        bool exists = false;
        for (const Qso& e : _repo->ListQso(key, q.call, std::numeric_limits<int>::max())) {
            if (e.call == q.call && e.qsoDate == q.qsoDate && e.timeOn == q.timeOn && e.band == q.band) { exists = true; break; }
        }
        if (exists) { ++duplicates; continue; }
        _repo->InsertQso(key, q);
        ++added;
    }
    RefreshTable();
    RefreshLogViews();

    QString msg = QString("Imported %1 QSOs.").arg(added);
    if (duplicates > 0) msg += QString("\n%1 already in the log (skipped).").arg(duplicates);
    if (result.rowsSkipped > 0) msg += QString("\n%1 lines skipped (no call or no readable date).").arg(result.rowsSkipped);
    msg += result.dayFirst ? "\nDates were read as day/month/year." : "\nDates were read as month/day/year.";
    QMessageBox::information(this, "Import CSV", msg);
}

void LogbookWindow::OnFindDuplicatesClicked() {
    auto groups = _repo->FindDuplicates(_activeLogKey);
    if (groups.empty()) {
        QMessageBox::information(this, "Find Duplicates", "No duplicates found - every call+band+mode combination in this log is unique.");
        return;
    }

    // Read-only report, not a second deletion UI - double-click a row to
    // jump straight to it in the main table/edit form (reusing the
    // existing edit-then-Delete-key workflow) rather than building a
    // separate delete mechanism here.
    auto* dialog = new QDialog(this);
    dialog->setWindowTitle(QString("Find Duplicates - %1 group(s)").arg(groups.size()));
    dialog->resize(560, 420);
    auto* layout = new QVBoxLayout(dialog);
    layout->addWidget(new QLabel(
        "Same call + band + mode logged more than once, regardless of date. Double-click a row to load that QSO into the edit form, "
        "then use the Delete key on the main table to remove whichever copy you don't want.",
        dialog));

    auto* table = new QTableWidget(dialog);
    table->setColumnCount(4);
    table->setHorizontalHeaderLabels({"Call", "Band/Mode", "Date", "Time"});
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->horizontalHeader()->setStretchLastSection(true);

    int row = 0;
    for (const auto& g : groups) table->setRowCount(table->rowCount() + static_cast<int>(g.entries.size()));
    for (const auto& g : groups) {
        QString bandMode = QString("%1 / %2").arg(g.band.has_value() ? QString::fromStdString(*g.band) : "-",
                                                    g.mode.has_value() ? QString::fromStdString(*g.mode) : "-");
        for (const auto& e : g.entries) {
            auto* callItem = new QTableWidgetItem(QString::fromStdString(g.call));
            callItem->setData(Qt::UserRole, QVariant::fromValue<qlonglong>(e.id));
            callItem->setFlags(callItem->flags() & ~Qt::ItemIsEditable);
            table->setItem(row, 0, callItem);
            table->setItem(row, 1, MakeReadOnlyItem(bandMode));
            table->setItem(row, 2, MakeReadOnlyItem(FormatQsoDate(e.qsoDate)));
            table->setItem(row, 3, MakeReadOnlyItem(FormatQsoTime(e.timeOn)));
            row++;
        }
    }
    table->resizeColumnsToContents();
    connect(table, &QTableWidget::cellDoubleClicked, this, [this, table, dialog](int r, int) {
        auto* item = table->item(r, 0);
        if (!item) return;
        int64_t id = item->data(Qt::UserRole).toLongLong();
        if (auto q = _repo->GetQsoById(_activeLogKey, id)) {
            StartEditQso(*q);
            dialog->close();
        }
    });
    layout->addWidget(table, 1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::close);
    connect(buttons, &QDialogButtonBox::accepted, dialog, &QDialog::close);
    layout->addWidget(buttons);

    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->show();
}

void LogbookWindow::OnHamQthLoginClicked() {
    auto* dialog = new QDialog(this);
    dialog->setWindowTitle("HamQTH Login");
    auto* layout = new QVBoxLayout(dialog);
    layout->addWidget(new QLabel(
        "Enter your own HamQTH.com account (free to register at hamqth.com if you don't have one). Used only to look up callsigns' "
        "Name/QTH/Grid Square - never sent anywhere except hamqth.com.",
        dialog));
    auto* form = new QFormLayout();
    auto* userBox = new QLineEdit(_hamQthService->Username(), dialog);
    form->addRow("Username:", userBox);
    auto* passBox = new QLineEdit(_hamQthService->Password(), dialog);
    passBox->setEchoMode(QLineEdit::Password);
    form->addRow("Password:", passBox);
    layout->addLayout(form);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, dialog);
    connect(buttons, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    layout->addWidget(buttons);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    if (dialog->exec() == QDialog::Accepted) {
        _hamQthService->SetCredentials(userBox->text().trimmed(), passBox->text());
    }
}

void LogbookWindow::OnLookupNameClicked() {
    QString callsign = _callBox->text().trimmed().toUpper();
    if (callsign.isEmpty()) {
        QMessageBox::information(this, "HamQTH Lookup", "Enter a callsign in the Call field first.");
        return;
    }
    _hamQthStatusLabel->setText("HamQTH: looking up " + callsign + "...");
    _hamQthService->Lookup(callsign);
}

void LogbookWindow::RefreshLogViews() {
    if (_statsWindow && _statsWindow->isVisible()) _statsWindow->SetLogKey(_activeLogKey);
    if (_mapsWindow && _mapsWindow->isVisible()) _mapsWindow->Refresh();
}

void LogbookWindow::RefreshTable() {
    std::string search = _searchBox->text().trimmed().toStdString();
    auto rows = _repo->ListQso(_activeLogKey, search);

    _logTable->setSortingEnabled(false);
    _logTable->setRowCount(static_cast<int>(rows.size()));
    const HomePosition home = ReadHomeLocation();   // once, not for every row
    for (int row = 0; row < static_cast<int>(rows.size()); row++) {
        const Qso& q = rows[static_cast<size_t>(row)];
        auto* dateItem = new SortKeyItem(FormatQsoDate(q.qsoDate), QsoDateTimeKey(q.qsoDate, q.timeOn));
        dateItem->setData(Qt::UserRole, QVariant::fromValue<qlonglong>(q.id));
        _logTable->setItem(row, 0, dateItem);
        _logTable->setItem(row, 1, MakeReadOnlyItem(FormatQsoTime(q.timeOn)));
        auto* callItem = MakeReadOnlyItem(QString::fromStdString(q.call));
        if (q.gridSquare.has_value()) callItem->setData(Qt::UserRole, QString::fromStdString(*q.gridSquare));   // for Point antenna
        _logTable->setItem(row, 2, callItem);
        _logTable->setItem(row, 3, MakeReadOnlyItem(q.band.has_value() ? QString::fromStdString(*q.band) : ""));
        _logTable->setItem(row, 4, MakeReadOnlyItem(q.mode.has_value() ? QString::fromStdString(*q.mode) : ""));
        _logTable->setItem(row, 5, new SortKeyItem(q.freqKhz.has_value() ? QString::number(*q.freqKhz / 1000.0, 'f', 4) : QString(), q.freqKhz.value_or(0.0)));
        _logTable->setItem(row, 6, MakeReadOnlyItem(q.rstSent.has_value() ? QString::fromStdString(*q.rstSent) : ""));
        _logTable->setItem(row, 7, MakeReadOnlyItem(q.rstRcvd.has_value() ? QString::fromStdString(*q.rstRcvd) : ""));
        _logTable->setItem(row, 8, MakeReadOnlyItem(q.name.has_value() ? QString::fromStdString(*q.name) : ""));
        _logTable->setItem(row, 9, MakeReadOnlyItem(q.dxccName.has_value() ? QString::fromStdString(*q.dxccName) : ""));
        const auto distance = FindContactDistance(QString::fromStdString(q.call), q.band.has_value() ? QString::fromStdString(*q.band) : QString(),
                                                 q.gridSquare.has_value() ? QString::fromStdString(*q.gridSquare) : QString(), home);
        _logTable->setItem(row, 10, new SortKeyItem(distance ? ShortDistance(*distance) : QString(), distance ? distance->km : -1.0));
        _logTable->setItem(row, 11, MakeReadOnlyItem(q.qslSent == "Y" ? "Y" : ""));
        _logTable->setItem(row, 12, MakeReadOnlyItem(q.qslRcvd == "Y" ? "Y" : ""));
        _logTable->setItem(row, 13, MakeReadOnlyItem(q.comment.has_value() ? QString::fromStdString(*q.comment) : ""));
    }
    _logTable->setSortingEnabled(true);

    auto stats = _repo->Stats(_activeLogKey);
    QString label = _activeLogKey == "11m" ? "countries" : "entities";
    _statsLine->setText(QString("%1 QSOs — %2 %3").arg(stats.total).arg(stats.entities).arg(label));
}

} // namespace hl2::gui
