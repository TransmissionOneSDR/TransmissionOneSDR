#pragma once

#include <memory>
#include <optional>

#include <QMainWindow>
#include <QString>

#include "hl2/logbook/qso_repository.hpp"

class QCheckBox;
class QCloseEvent;
class QShowEvent;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QShortcut;
class QTableWidget;
namespace hl2::gui { class TableLookBoard; }
class QTimer;

// Logbook Phase 1 (2026-08-13, the project plan) - the "have my
// logbook in CPP23" window: Ham/11m toggle, a new-QSO entry form, live
// DXCC/duplicate hints, and a sortable/searchable QSO table - same field
// set, same defaults, same double-click-to-edit/Delete-key-to-remove table
// behavior, same "RST Rcvd auto-fills ONCE per fresh entry, not a live
// binding" convention.
//
// Owns its own QsoRepository (constructed with NO directoryOverride, so
// it points at the real `%LOCALAPPDATA%\HL2Controller\
// logbook_{ham,11m}.sqlite3` files - see QsoRepository's own header
// remarks). This is deliberate: the whole point is the operator's real
// logbook showing up here.
//
// Follows the same modeless/hide-not-close/lazily-constructed/geometry-
// persisted-via-QSettings pattern as TxMetersWindow/VfoFavoritesWindow -
// see this app's other floating windows for the template. Deliberately
// does NOT retune the radio on any table interaction (double-click loads
// a row back into the entry form for editing, nothing more) - the
// logbook table has no click-to-tune behavior (only the separate DX
// Cluster panel does, out of scope this pass).
namespace hl2::gui {

class MainWindow;
class DxClusterPanel;
class StatsWindow;
class MapsWindow;
class HamQthService;

class LogbookWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit LogbookWindow(MainWindow* mainWindow, QWidget* parent = nullptr);
    ~LogbookWindow() override;

    LogbookWindow(const LogbookWindow&) = delete;
    LogbookWindow& operator=(const LogbookWindow&) = delete;

    /// DX Cluster spot spectrum overlay, 2026-08-27 (user: "if using the
    /// show dx spots tab use the server setup we have and auto connect") -
    /// one-line public forwarder to _dxClusterPanel's own
    /// ConnectAllSavedServers, same reasoning as MainWindow's own
    /// TouchTuneToFrequencyMhz forwarder (_dxClusterPanel itself stays
    /// private - this is a different class/translation unit). Safe to
    /// call even if _dxClusterPanel somehow isn't built yet (shouldn't
    /// happen - it's constructed in this window's own constructor before
    /// anyone outside could reach it, but guarded anyway).
    ///
    /// logKey, 2026-08-28 (user: "for 11m cb band only connect only to
    /// the 11m server when actually using 11m cb band" / "for all other
    /// ham bands only use the ham band servers when ham bands are
    /// selected") - real bug: this always connected whatever log was
    /// currently active (LogbookWindow's own default "ham"), regardless
    /// of which band the radio was actually tuned to when "Show DX
    /// Spots" got checked - a user on 11m CB got ham cluster servers
    /// connected, never the 11m ones actually relevant to their
    /// activity. MainWindow now determines the real current band itself
    /// (OcBandIndexForFreq/kBands, both private to that class - the
    /// detection has to happen there) and passes the matching log key in,
    /// which SwitchLog's normal path applies before connecting - same
    /// "log follows the actual band" behavior the Ham/11m toggle buttons
    /// already give a manual click.
    void ConnectDxClusterSavedServers(const std::string& logKey);

    /// Real bug found 2026-08-28 (app hung indefinitely on close whenever
    /// the Maps window was open - same "qApp->quit() doesn't close other
    /// top-level windows" bug class the 2026-08-15 close fix addressed,
    /// recurring one level deeper): MainWindow::closeEvent explicitly
    /// closes every top-level window IT owns directly, including this one
    /// - but _statsWindow/_mapsWindow are THIS window's own independent
    /// top-level windows (own QMainWindow, no parent - see MapsWindow's
    /// own remarks), invisible to MainWindow's list. MainWindow::closeEvent
    /// now calls this alongside its own `_logbookWindow->close()`.
    void CloseOwnedWindows();

    /// Same "MainWindow can't see this window's own children" reasoning as
    /// CloseOwnedWindows just above, applied to the 2026-09-13 accent-color
    /// theme feature - _statsWindow/_mapsWindow are independent top-level
    /// windows MainWindow's own ApplyAccentColorToAllWindows has no direct
    /// pointer to, so it calls this instead of reaching them itself.
    void ReapplyTheme();

    /// Read-only accessors for MainWindow's own waterfall Map/Globe
    /// overlay, 2026-08-29 - the exact same _repo/_dxClusterPanel pointers
    /// already handed to MapsWindow's own constructor below (BuildUi),
    /// exposed here so MainWindow can wire a SECOND, independent pair of
    /// CoverageMapWidget/Globe3DWidget instances (the overlay) the
    /// identical way, without a second QsoRepository/DxClusterPanel.
    [[nodiscard]] hl2::logbook::QsoRepository* Repo() const { return _repo.get(); }

    /// Live Translation 2026-09-25: puts a callsign (and a note) into the entry form and shows the window; nothing is saved until the
    /// operator presses the normal submit button, so a mis-heard callsign is never logged automatically.
    void PrefillCallsign(const QString& callsign, const QString& note);

    /// Quick entry: new date/time, the radio's frequency, band and mode, and an RST from the live meter; shows the window with the cursor in
    /// Call. Typing a call and pressing Enter then logs the contact. Nothing is saved until Enter / the Log button.
    void QuickEntry(bool bringToFront = true);
    /// A DX spot was clicked: tune is already done, so fill the form from the radio and put the spotted call in Call (window not raised).
    void PrefillForSpot(const QString& call);
    [[nodiscard]] DxClusterPanel* GetDxClusterPanel() const { return _dxClusterPanel; }
    /// "ham" or "11m": the log the window is showing (the Logbook Stats HUD reports on it).
    [[nodiscard]] const std::string& ActiveLogKey() const { return _activeLogKey; }
    void ShowStatsWindow();

    /// A contact was written to the log from outside this window (automatic FT8/FT4 logging): the list is read again.
    void NoteContactAdded() { RefreshTable(); RefreshLogViews(); }

protected:
    void closeEvent(QCloseEvent* event) override;
    void showEvent(QShowEvent* event) override;   // built hidden at start-up, so the list and the "now" time are brought up to date

private:
    void BuildUi();
    // Save screen layout, 2026-08-14 - same construct-if-null+show+raise+
    // activate+persist"shown" shape as MainWindow's own Show*Window
    // methods (main_window.hpp's own remarks) - used by both the Stats/
    // Maps buttons AND this window's own constructor-time restore.
    void ShowMapsWindow();
    void SwitchLog(const std::string& logKey);
    void RefreshTable();
    void RefreshLogViews();   // an open Stats or Maps window, after the log itself changes
    void PrefillDateTime();
    void PrefillRstFromLiveMeter();
    void UpdateLocalTimeLabel();
    void CheckCallsignEntry();
    void OnSubmitClicked();
    void StartEditQso(const hl2::logbook::Qso& q);
    void CancelEdit();
    void OnTableDoubleClicked(int row, int column);
    void ShowQslCardForRow(int row);   // opens the QSL Cards window on the cards of this contact (found by callsign in the file name)
    void OnTableContextMenu(const QPoint& pos);
    void DeleteSelectedRow();
    void OnExportAdifClicked();
    void OnExportCabrilloClicked();   // contest log for the sponsor
    void AdvanceContestSerial();      // after a logged contact: next serial number into Sent exch
    void OnContestModeToggled(bool on);
    void OnImportAdifClicked();
    void OnExportCsvClicked();
    void OnImportCsvClicked();
    // Whole-log duplicate scanner, 2026-09-28 (feature-audit gap: the only
    // existing duplicate check, CheckDuplicateToday, is same-UTC-day-only
    // - a log merged from another source, or a station worked again weeks
    // later, was never flagged). See QsoRepository::FindDuplicates's own
    // remarks for the query.
    void OnFindDuplicatesClicked();
    // Free HamQTH.com callsign lookup, 2026-09-28 (feature-audit gap: QRZ
    // was already correctly ruled out - see this repo's CLAUDE.md - since
    // it needs a paid Logbook Data subscription; HamQTH is the free
    // alternative). See HamQthService's own header remarks.
    void OnHamQthLoginClicked();
    void OnLookupNameClicked();

    MainWindow* _mainWindow; // not owned - read-only access to CurrentSignalPercent()/CurrentFrequencyMhz() only

    std::unique_ptr<hl2::logbook::QsoRepository> _repo;
    std::string _activeLogKey = "ham";
    std::optional<int64_t> _editingId;

    // HamQTH lookup, 2026-09-28 (feature-audit gap) - owned here rather
    // than as a singleton (unlike BandConditionsService, this has no
    // "shared by the whole app" state to justify one - session-id
    // caching only matters within one lookup session at a time).
    HamQthService* _hamQthService = nullptr;

    // Log toggle
    QPushButton* _hamLogButton = nullptr;
    QPushButton* _elevenMLogButton = nullptr;
    QPushButton* _statsButton = nullptr;
    QPushButton* _mapsButton = nullptr;
    QPushButton* _exportAdifButton = nullptr;
    QPushButton* _exportCabrilloButton = nullptr;
    QCheckBox* _contestCheck = nullptr;   // contest mode: Sent exch is an automatic serial number
    QLineEdit* _stxBox = nullptr;         // exchange sent
    QLineEdit* _srxBox = nullptr;         // exchange received
    QPushButton* _importAdifButton = nullptr;
    QPushButton* _findDuplicatesButton = nullptr;
    QComboBox* _dupeWindowCombo = nullptr;   // how far back a same call+band+mode counts as a dupe
    QLabel* _historyHint = nullptr;           // "Last worked ..." line from the log
    bool _historyAutofilled = false;          // Name / Grid were filled from history (cleared again when the call changes)
    QString _historyName;                     // what was autofilled, so only an untouched value is cleared again
    QString _historyGrid;
    bool _timeAutoFilled = true;              // Date / Time still hold the automatic "now" (refreshed when the contact is logged)
    QPushButton* _hamQthLoginButton = nullptr;

    // Entry form
    QLabel* _entryPanelTitle = nullptr;
    QLineEdit* _callBox = nullptr;
    QLineEdit* _dateBox = nullptr;
    QLineEdit* _timeBox = nullptr;
    QLabel* _localTimeLabel = nullptr;
    QLineEdit* _freqBox = nullptr;
    QComboBox* _bandCombo = nullptr;
    QComboBox* _modeCombo = nullptr;
    QLineEdit* _rstSentBox = nullptr;
    QLineEdit* _rstRcvdBox = nullptr;
    QLineEdit* _nameBox = nullptr;
    QPushButton* _lookupNameButton = nullptr; // HamQTH lookup, 2026-09-28 (feature-audit gap) - fills Name/Grid from _callBox
    QLabel* _hamQthStatusLabel = nullptr; // separate from _dxccHint - a lookup result shouldn't clobber the worked-before/DXCC hint
    QLineEdit* _gridSquareBox = nullptr; // Maidenhead grid of the worked station, 2026-09-28 (feature-audit gap) - see Qso::gridSquare's own remarks
    QLineEdit* _commentBox = nullptr;
    QPushButton* _dictateButton = nullptr;   // hold to dictate a note (see TranslationService::BeginNoteDictation)
    QLabel* _dictateStatus = nullptr;
    QCheckBox* _qslSentCheck = nullptr;
    QComboBox* _qslSentViaCombo = nullptr; // Paper/LoTW/eQSL/Club Log/Other - see Qso::qslSentVia's own remarks
    QCheckBox* _qslRcvdCheck = nullptr;
    QComboBox* _qslRcvdViaCombo = nullptr;
    QString _gridCall;                   // the call in the form when the grid square was entered
    QLabel* _theirTimeLabel = nullptr;   // local time where the callsign in the form is
    void UpdateTheirTime(bool note = true);   // note: also put them on the Contact clock
    QLabel* _dxccHint = nullptr;
    QLabel* _dupHint = nullptr;
    QPushButton* _submitButton = nullptr;
    QPushButton* _cancelEditButton = nullptr;

    // Table + search
    QLineEdit* _searchBox = nullptr;
    // Debounce, 2026-09-13 perf fix - _searchBox used to call RefreshTable
    // (a full LIKE-query SQLite round-trip) on every single keystroke;
    // harmless at today's small logbook size but doesn't scale. Restarted
    // on every textChanged, single-shot, so a fast typist only triggers
    // one real query after they pause rather than one per character.
    QTimer* _searchDebounceTimer = nullptr;
    QTableWidget* _logTable = nullptr;
    hl2::gui::TableLookBoard* _lookBoard = nullptr;
    QPushButton* _showQslButton = nullptr;
    QCheckBox* _autoQslCheck = nullptr;        // "Auto-show QSL card": a callsign typed into the entry form brings up its card (saved: logbook/autoShowQsl)
    QTimer* _autoQslTimer = nullptr;           // single-shot: waits for a pause in typing before looking for the card
    QLabel* _statsLine = nullptr;
    QShortcut* _deleteShortcut = nullptr;

    // DX Cluster Phase 1 (2026-08-14, the project plan) - third
    // splitter pane, embedded here (not a new floating window), docked
    // beside the logbook table. Shares this window's OWN _repo (not a
    // second QsoRepository instance) for spot coloring/alerts.
    DxClusterPanel* _dxClusterPanel = nullptr;

    // Stats Window Phase 1 (2026-08-14, the project plan) -
    // lazily constructed on first "Stats" click, same hide-not-close
    // floating-window pattern as this window itself. Shares THIS
    // window's own _repo (not a second QsoRepository instance).
    std::unique_ptr<StatsWindow> _statsWindow;

    // Maps Phase 1 (2026-08-14, the project plan) - lazily
    // constructed on first "Maps" click, same pattern as _statsWindow
    // above. Shares THIS window's own _repo AND _dxClusterPanel (not a
    // second QsoRepository/DxClusterPanel instance).
    std::unique_ptr<MapsWindow> _mapsWindow;
};

} // namespace hl2::gui
