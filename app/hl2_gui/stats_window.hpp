#pragma once

#include <string>
#include <unordered_map>
#include <utility>

#include <QMainWindow>

#include "hl2/logbook/qso_repository.hpp"

class QCheckBox;
class QCloseEvent;
class QLabel;
class QProgressBar;
class QVBoxLayout;
class QWidget;
namespace hl2::gui { class ScoreBoard; }

// Stats Window Phase 1 (2026-08-14, the project plan) - summary
// cards, DXCC Award Progress (worked vs. total entities, "still needed"
// list), a Best DX section (haversine distance from home QTH to the
// farthest worked entities), and four bar-chart-style breakdowns (By Band,
// By Mode, Most Active Hour, Top Entities/Countries). Plain widgets only -
// no Qt Charts dependency, a deliberate choice
// (see this feature's own plan).
//
// Opened from LogbookWindow via a new "Stats" button - follows the same
// hide-not-close/lazily-constructed/geometry-persisted-via-QSettings
// pattern as LogbookWindow itself (see LogbookWindow's own header
// remarks for the template this class copies).
namespace hl2::gui {

class MainWindow;

class StatsWindow : public QMainWindow {
    Q_OBJECT

public:
    /// mainWindow: not owned, stored only for parity with this app's
    /// other floating windows (no live-radio state is read by this
    /// window today). repo: LogbookWindow's own already-open
    /// QsoRepository (NOT owned here - same real
    /// %LOCALAPPDATA%\HL2Controller\logbook_*.sqlite3 files, this window
    /// only ever issues read-only SELECT queries against it).
    explicit StatsWindow(MainWindow* mainWindow, hl2::logbook::QsoRepository* repo, QWidget* parent = nullptr);
    ~StatsWindow() override;

    StatsWindow(const StatsWindow&) = delete;
    StatsWindow& operator=(const StatsWindow&) = delete;

    /// Switches which log ("ham"/"11m") this window reports on and
    /// re-runs every query below against it.
    void SetLogKey(const std::string& logKey);

    /// Re-runs every stats query against _repo for _logKey and rebuilds
    /// every section's widgets. Safe to call any time (e.g. LogbookWindow
    /// could call this again on show() in a future pass if live-refresh
    /// is ever wanted - Phase 1 only calls it from SetLogKey/the ctor).
    void Refresh();

    /// Re-applies the panel theme (accent and gradient), including the summary cards.
    void ReapplyTheme();

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void BuildUi();
    void RebuildSummaryCards(const hl2::logbook::QsoStatsDetailed& stats);
    void RebuildAwardProgress();
    void RebuildBestDx();
    void RebuildBarSections(const hl2::logbook::QsoStatsDetailed& stats);
    void RebuildActivity();

    /// Shared bar-row builder used by every bar-chart-style section
    /// (Award Progress reuses this too, with a single row). Fixed track
    /// width (kBarTrackWidthPx) rather than a resize-dependent layout -
    /// see this class's own .cpp remarks.
    [[nodiscard]] QWidget* MakeBarRow(const QString& label, double value, double max, const QString& unit = "");

    MainWindow* _mainWindow; // not owned
    hl2::logbook::QsoRepository* _repo; // not owned - LogbookWindow's own instance
    std::string _logKey = "ham";

    // --- Summary cards ---
    QLabel* _totalCardValue = nullptr;
    ScoreBoard* _scoreBoard = nullptr;
    QWidget* _cardRow = nullptr;
    int _awardWorked = 0;
    int _awardTotal = 0;
    QString _awardTitle;
    void UpdateScoreBoard();
    QLabel* _entitiesCardLabel = nullptr;
    QLabel* _entitiesCardValue = nullptr;
    QLabel* _todayCardValue = nullptr;
    QLabel* _qslCardValue = nullptr;

    // --- DXCC Award Progress ---
    QLabel* _awardHeaderLabel = nullptr;
    QVBoxLayout* _awardBarLayout = nullptr;
    QLabel* _stillNeededLabel = nullptr;
    /// Confirmed-only toggle, 2026-09-28 (feature-audit gap: this section
    /// used to count every entity ever WORKED, never CONFIRMED - a real
    /// DXCC award needs QSL-confirmed contacts). Unchecked = worked
    /// (original behaviour, unchanged default), checked = qsl_rcvd='Y'
    /// only (QsoRepository::ConfirmedEntities/ConfirmedHamEntities).
    QCheckBox* _awardConfirmedOnlyCheck = nullptr;

    // --- Best DX ---
    QLabel* _bestDxHeaderLabel = nullptr;
    QVBoxLayout* _bestDxLayout = nullptr;

    // --- Bar-chart sections ---
    QVBoxLayout* _byBandLayout = nullptr;
    QVBoxLayout* _byModeLayout = nullptr;
    QVBoxLayout* _byHourLayout = nullptr;
    QLabel* _topEntitiesHeaderLabel = nullptr;
    QVBoxLayout* _topEntitiesLayout = nullptr;

    /// Activity trend, 2026-09-28 (feature-audit gap: Stats was a
    /// current-snapshot-only view, no QSOs-per-day history at all).
    QVBoxLayout* _activityLayout = nullptr;

    static constexpr int kBarTrackWidthPx = 300;
};

} // namespace hl2::gui
