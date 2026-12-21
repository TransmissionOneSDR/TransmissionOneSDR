#pragma once

#include <chrono>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <QWidget>

#include "hl2/dxcluster/cluster_manager.hpp"
#include "hl2/dxcluster/spot_parser.hpp"
#include "hl2/dxcluster/spot_status.hpp"
#include "table_data.hpp"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QTimer;

namespace hl2::logbook {
class QsoRepository;
}

// DX Cluster Phase 1 (2026-08-14, the project plan) - live telnet
// spot feed panel, embedded as LogbookWindow's third QSplitter pane (see
// logbook_window.cpp:BuildUi). Owns a ClusterManager (network) and
// reads SpotStatus (via the SAME QsoRepository LogbookWindow already owns
// - passed in, not duplicated) for spot coloring/alerts.
//
// ClusterManager's callbacks fire on a ClusterConnection's own background
// io-thread (see cluster_connection.hpp's own remarks) - every handler in
// this class that touches a widget is marshaled onto the Qt GUI thread via
// QMetaObject::invokeMethod(..., Qt::QueuedConnection), same convention
// main_window.cpp already uses for RadioSession's own background-thread
// callbacks.
namespace hl2::gui {

class MainWindow;

class DxClusterPanel : public QWidget {
    Q_OBJECT

public:
    /// mainWindow: used only for the existing TouchTuneToFrequencyMhz/
    /// TouchSetRxMode retune path (double-click-to-tune) - never a new
    /// tuning mechanism, never touches TX. repo: LogbookWindow's own
    /// already-open QsoRepository (NOT owned here - same real
    /// %LOCALAPPDATA%\HL2Controller\logbook_*.sqlite3 files, SpotStatus
    /// just reads it for spot coloring/alerts).
    explicit DxClusterPanel(MainWindow* mainWindow, hl2::logbook::QsoRepository* repo, QWidget* parent = nullptr);
    ~DxClusterPanel() override;

    DxClusterPanel(const DxClusterPanel&) = delete;
    DxClusterPanel& operator=(const DxClusterPanel&) = delete;

    /// Called by LogbookWindow's own SwitchLog - reloads the saved server
    /// list/callsign for whichever log (Ham/11m) is now active. Existing
    /// live connections are NOT torn down by a log switch - connections
    /// stay tagged with whichever log was active when they were made, via
    /// each Spot's own Src/host, not the currently active log.
    void SetActiveLog(const std::string& logKey);

    /// DX Cluster spot spectrum overlay, 2026-08-27 (user: "if using the
    /// show dx spots tab use the server setup we have and auto connect") -
    /// public twin of the "Connect All" button's own OnConnectAllClicked
    /// (same body - connects every saved server for whichever log is
    /// currently active, using the panel's own saved callsign (nothing connects
    /// until one has been entered), callable from MainWindow (via
    /// LogbookWindow's own one-line forwarder) without needing this
    /// panel's UI to be visible at all. Silently no-ops (no popup) if
    /// there are no saved servers yet - unlike the button's own version,
    /// this can fire from a checkbox toggle with no visible panel to
    /// anchor a QMessageBox to, and "no servers configured yet" isn't an
    /// error worth interrupting the operator over in that context.
    void ConnectAllSavedServers();

    /// Band-follow auto-connect, 2026-08-28 (user: "make sure on 11 m cb
    /// band that the server only logs in the 11m band server not the ham
    /// ones until they are needed" / "so if i switch bands to the ham
    /// bands the use the servers for the hambands") - disconnects any
    /// currently-live connection whose host:port belongs to the OTHER
    /// log's saved server list (leaves anything in `logKeyToKeep`'s own
    /// list untouched, so an already-connected server there isn't
    /// needlessly reconnected). Deliberately separate from SetActiveLog's
    /// own no-teardown behavior (still correct for a manual Ham/11m tab
    /// click, where interrupting a live session on a tab-peek would be
    /// wrong) - only MainWindow's own band-change-driven auto-follow path
    /// calls this.
    void DisconnectOtherLogServers(const std::string& logKeyToKeep);
    /// True if a callsign has been saved for either log, i.e. there is something to connect with at start-up.
    [[nodiscard]] static bool HasAnySavedCallsign();

    /// DX spots on the Logbook Maps window, 2026-08-28 (user: "add the
    /// function to show spots on the map along with the ability to click
    /// on a spot to tune") - lets CoverageMapWidget/Globe3DWidget read a
    /// live, already-pruned snapshot without duplicating this panel's own
    /// storage/pruning (`_spots` is kept current by OnSpotReceivedUi/
    /// PruneOldSpots regardless of whether this panel's own UI is
    /// visible). Callers should treat the reference as transient - re-call
    /// this rather than holding onto it, since `_spots` can be mutated at
    /// any point a new spot arrives or the 5s prune tick fires.
    [[nodiscard]] const std::vector<hl2::dxcluster::Spot>& CurrentSpots() const { return _spots; }
    /// How many new spots have come in since the program started (it only goes up), for the lists that flash on one.
    [[nodiscard]] quint64 ArrivedCount() const { return _arrivedCount; }
    [[nodiscard]] const std::string& ActiveLog() const { return _activeLog; }

    /// What a HUD copy of this table needs so it behaves exactly like this panel: the panel's own filter, the row tint (worked-before colouring), and the
    /// double-click action (tune to the spot and prefill the logbook entry).
    [[nodiscard]] hl2::gui::tabledata::DxFilter CurrentFilter() const;
    [[nodiscard]] std::string SpotColorHexFor(const hl2::dxcluster::Spot& spot) const { return RowColorHex(spot); }
    void ActivateSpot(const hl2::dxcluster::Spot& spot);
    /// A spot from a source that is not a telnet cluster server (the ClusterDX feed): listed, coloured, alerted and mapped exactly like one a server sent.
    void InjectSpot(const hl2::dxcluster::Spot& spot) { OnSpotReceivedUi(spot); }

    /// What the DX spots HUD list needs for the panel's own Connect, SH/DX and Auto-tune controls (the same actions as the buttons here).
    [[nodiscard]] bool AnyConnection() const;   // at least one server connected or connecting
    // For Help > Why isn't it working?
    [[nodiscard]] int ConnectionCount() const;
    [[nodiscard]] int ConnectionsUp() const;
    [[nodiscard]] int SavedServerCount() const { return static_cast<int>((_activeLog == "11m" ? _elevenMServers : _hamServers).size()); }
    [[nodiscard]] bool HasLoginCallsign() const { return !LoginCallsign().empty(); }
    void DisconnectAllServers() { OnDisconnectAllClicked(); }
    void SendShdx() { OnShdxClicked(); }
    /// The DX Spots window has been opened: asks the connected servers for their latest spots (reconnecting any that dropped
    /// out), and redraws the lists and the spots on the spectrum at once. The servers are asked at most every 20 seconds.
    void RefreshSpots();
    [[nodiscard]] bool AutoTuneOn() const { return _autoTuneEnabled; }
    void SetAutoTune(bool on);

    /// Stops the prune timer and disconnects every connection. Called from
    /// the destructor (Qt's own parent-owns-child deletion tears this
    /// panel down at process exit, same as every other real network
    /// connection in this app) - also safe to call early/more than once,
    /// same "explicit Shutdown, idempotent" convention this app's
    /// AmplifierPanel/AntennaSwitchPanel use. LogbookWindow's
    /// own closeEvent only hides the window (doesn't destroy it), so
    /// connections deliberately stay live across a hide (a log-tab switch
    /// or window hide never tears down an active telnet session).
    void Shutdown();

signals:
    // Maps Phase 1 (2026-08-14, the project plan) - lets
    // LiveMapWidget (app/hl2_gui/live_map_widget.hpp) plot new spots on
    // the Leaflet map without this panel needing to know Maps exists.
    // Emitted at the end of OnSpotReceivedUi, which already runs on the
    // GUI thread (marshaled there via QMetaObject::invokeMethod from
    // ClusterManager's own background io-thread - see this class's own
    // header remarks above) - a plain, already-thread-safe Qt signal
    // emission, no new threading concerns.
    void SpotReceived(const hl2::dxcluster::Spot& spot);
    /// The Ham / 11m-CB log was switched (the maps follow it: they clear and show that family's spots).
    void ActiveLogChanged(const QString& logKey);
    /// The spot list changed (a spot arrived or old ones were pruned) - for consumers that mirror the whole
    /// list (the TCI server pushing spots to the phone).
    void SpotsChanged();

private:
    void BuildUi();
    void LoadSettingsSeededIfMissing();
    void RenderServerDropdown();
    [[nodiscard]] std::vector<std::string>& ActiveSavedServers();
    void SaveServerList(const std::string& logKey, const std::vector<std::string>& servers);

    void OnSaveCallClicked();
    void OnConnectClicked();
    void OnConnectAllClicked();
    void OnDisconnectAllClicked();
    void OnAddConnectClicked();
    void OnDeleteServerClicked();
    void ConnectTo(const std::string& hostPort);
    [[nodiscard]] std::string LoginCallsign() const; // typed or saved callsign for the active log; empty if none (no built-in default)

    // Marshaled onto the GUI thread from ClusterManager's background
    // callbacks - see this class's own header remarks.
    void OnStatusChangedUi();
    void OnSpotReceivedUi(hl2::dxcluster::Spot spot);
    void OnRawTextReceivedUi(std::string hostPort, std::string text);

    void UpdateConnectionChips();
    void UpdateStatusBadge();
    void RenderSpotTable();
    void PruneOldSpots();
    [[nodiscard]] std::string RowColorHex(const hl2::dxcluster::Spot& spot) const;
    /// Cached wrapper around SpotStatus::Evaluate, 2026-09-13 perf fix -
    /// see _spotStatusCache's own remarks for why this exists.
    [[nodiscard]] hl2::dxcluster::SpotStatusResult GetSpotStatus(const hl2::dxcluster::Spot& spot) const;
    void OnTableDoubleClicked(int row, int column);
    void TuneTo(const hl2::dxcluster::Spot& spot);
    void MaybeAutoTune(const hl2::dxcluster::Spot& spot);
    void MaybeAlertNeeded(const hl2::dxcluster::Spot& spot);
    void MaybeAlertNewCall(const hl2::dxcluster::Spot& spot);
    /// The alert beep: only if the "Alert sound" option is on and the radio is NOT transmitting (never a sound during a transmission).
    void PlayAlertSound(int freqHz);
    /// What the alerts judge a spot by: 11m spots use the 11m log (GetSpotStatus); ham-band spots, when "Ham spots" is on, use the ham log
    /// (entity / callsign worked before on that band). Empty result = no alert possible.
    hl2::dxcluster::SpotStatusResult AlertStatus(const hl2::dxcluster::Spot& spot) const;
    void OnHamAlertsToggled(bool checked);
    void OnShdxClicked();
    void OnCommandEntered();
    void OnLifetimeChanged(int minutes);
    void OnAutoTuneToggled(bool checked);
    void OnNeededAlertToggled(bool checked);
    void OnAlertSoundToggled(bool checked);
    void OnNewCallAlertToggled(bool checked);
    void OnShowRawToggled(bool checked);
    void OnFilterChanged();

    MainWindow* _mainWindow; // not owned
    hl2::logbook::QsoRepository* _repo; // not owned - LogbookWindow's own instance
    std::unique_ptr<hl2::dxcluster::ClusterManager> _manager;

    /// SpotStatus::Evaluate result cache, 2026-09-13 perf fix - real found
    /// issue: RenderSpotTable (runs on every new spot AND every 5s
    /// PruneOldSpots tick) re-evaluates EVERY currently-displayed spot's
    /// worked/needed status via 2 SQLite queries each, up to
    /// kMaxDisplayedSpots=300 spots - up to 600 queries per pass, most of
    /// them re-computing something that hasn't changed since the last
    /// pass a few seconds ago. On top of that, a single new spot arriving
    /// used to re-evaluate the SAME spot 3 separate times in one event
    /// (RenderSpotTable + MaybeAlertNeeded + MaybeAlertNewCall). Keyed by
    /// call+"|"+band, short TTL rather than no expiry - a QSO logged mid-
    /// session should still update a spot's color/alert status reasonably
    /// promptly, not just once at cache-build time (unlike e.g. the
    /// Coverage Map's _latLonCache, which never changes for a fixed
    /// callsign so has no TTL at all).
    mutable std::unordered_map<std::string, std::pair<hl2::dxcluster::SpotStatusResult, std::chrono::steady_clock::time_point>> _spotStatusCache;
    static constexpr auto kSpotStatusCacheTtl = std::chrono::seconds(20);

    std::string _activeLog = "ham";
    std::vector<std::string> _hamServers;
    std::vector<std::string> _elevenMServers;
    std::string _hamCallsign;
    std::string _elevenMCallsign;

    int _spotLifetimeMin = 30;
    bool _autoTuneEnabled = false;
    bool _neededAlertEnabled = true;
    bool _newCallAlertEnabled = true;
    bool _alertSoundEnabled = true; // the beep of the two alerts (the on-screen toast is separate)
    bool _hamAlertsEnabled = false; // also run the two alerts for ham-band spots (judged against the ham log); 11m spots always do
    bool _showRaw = false;

    std::vector<hl2::dxcluster::Spot> _spots;
    quint64 _arrivedCount = 0;
    /// 1:1 with _spotTable's current rows (rebuilt every RenderSpotTable
    /// call) - lets OnTableDoubleClicked look up which Spot a clicked row
    /// corresponds to without round-tripping through table item text.
    std::vector<hl2::dxcluster::Spot> _displayedSpots;
    static constexpr size_t kMaxSpots = 500;
    static constexpr size_t kMaxDisplayedSpots = 300;

    std::unordered_map<std::string, std::chrono::steady_clock::time_point> _neededAlertedEntities;
    std::unordered_map<std::string, std::chrono::steady_clock::time_point> _newCallAlertedCalls;
    std::chrono::steady_clock::time_point _lastAutoTuneAt{};
    std::chrono::steady_clock::time_point _lastRefreshAt{};   // when RefreshSpots last asked the servers
    std::chrono::steady_clock::time_point _refreshUntil{};    // while their replies are coming in

    QTimer* _pruneTimer = nullptr;

    // --- Widgets ---
    QLabel* _callsignLabel = nullptr;
    QLineEdit* _myCallBox = nullptr;
    QPushButton* _saveCallButton = nullptr;

    QLabel* _serverListLabel = nullptr;
    QComboBox* _serverDropdown = nullptr;
    QPushButton* _deleteServerButton = nullptr;
    QLineEdit* _customServerBox = nullptr;
    QPushButton* _addConnectButton = nullptr;

    QPushButton* _connectButton = nullptr;
    QPushButton* _connectAllButton = nullptr;
    QPushButton* _disconnectAllButton = nullptr;
    QLabel* _statusBadge = nullptr;
    QListWidget* _connectionList = nullptr;
    QLabel* _alertToastLabel = nullptr;

    QComboBox* _bandFilterCombo = nullptr;
    QComboBox* _modeFilterCombo = nullptr;
    QLineEdit* _callFilterBox = nullptr;

    QTableWidget* _spotTable = nullptr;
    QLabel* _spotCountLabel = nullptr;

    QLineEdit* _shdxCountBox = nullptr;
    QPushButton* _shdxButton = nullptr;
    QLineEdit* _commandBox = nullptr;

    QCheckBox* _autoTuneCheck = nullptr;
    QCheckBox* _neededAlertCheck = nullptr;
    QCheckBox* _newCallAlertCheck = nullptr;
    QCheckBox* _alertSoundCheck = nullptr;
    QCheckBox* _hamAlertsCheck = nullptr;
    QCheckBox* _showRawCheck = nullptr;
    QSpinBox* _lifetimeSpin = nullptr;

    QPlainTextEdit* _rawFeedBox = nullptr;
};

} // namespace hl2::gui
