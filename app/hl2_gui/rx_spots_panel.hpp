#pragma once

#include <string>
#include <unordered_map>
#include <unordered_set>

#include <QWidget>

#include "hl2/dxcluster/spot_parser.hpp"

class QLabel;
class QTableWidget;
class QTimer;

namespace hl2::gui {

class MainWindow;
class DxClusterPanel;

/// Per-receiver DX Cluster spot table, 2026-09-28 (user: "the list of
/// spots thats in the dx cluster section can we have a tab just to show
/// the spots in that table in rx1 and rx2 waterfall window depending on
/// the band in use", then "place the tab for that in the row below the
/// waterfall") - a compact, read-only mirror of DxClusterPanel's own spot
/// table, filtered to whichever band THIS receiver is currently tuned to.
///
/// Deliberately does NOT own a second cluster connection or a second copy
/// of the spot list - reads LogbookWindow's own single DxClusterPanel
/// instance (SetDxClusterPanel, same "one real network resource, several
/// display consumers" pattern CoverageMapWidget/Globe3DWidget/
/// LiveMapWidget already use for the exact same spot feed - see
/// DxClusterPanel::CurrentSpots's own header remarks).
///
/// Band filtering (SetTunedBand) mirrors CoverageMapWidget::SetTunedBand
/// exactly - MainWindow's own SyncDxClusterServersToCurrentBand (RX1) /
/// SyncRx2WaterfallOverlayBand (RX2) already compute the tuned band on
/// every real retune path and push it to every other per-band spot
/// consumer; this widget is wired into that same call, nothing new to
/// trigger it.
class RxSpotsPanel : public QWidget {
    Q_OBJECT

public:
    /// mainWindow: used only for TuneRx1ToSpot/TuneRx2ToSpot (double-click
    /// to tune - never a new tuning mechanism). isRx2 picks which of those
    /// two forwarders a double-click calls.
    explicit RxSpotsPanel(MainWindow* mainWindow, bool isRx2, QWidget* parent = nullptr);

    /// Same "read a live snapshot, connect to SpotsChanged, never own the
    /// data" contract as CoverageMapWidget::SetDxClusterPanel.
    void SetDxClusterPanel(DxClusterPanel* panel);

    /// Empty string = show every spot regardless of band (matches
    /// CoverageMapWidget::SetTunedBand's own "not just filtered further,
    /// filtered when non-empty" convention).
    void SetTunedBand(const std::string& band);
    void ApplyLook();   // the table, or the chosen drawn layout

protected:
    void showEvent(QShowEvent* event) override;

public:

private:
    void Rebuild();
    void FollowReceiverBand();
    void OnCellDoubleClicked(int row, int column);
    void PulseFreshRows(); // colours and fades the rows of spots that just arrived

    MainWindow* _mainWindow; // not owned
    DxClusterPanel* _dxClusterPanel = nullptr; // not owned
    bool _isRx2 = false;
    std::string _tunedBand;

    QTableWidget* _table = nullptr;
    class DxBoard* _board = nullptr;
    QLabel* _filterLabel = nullptr;   // says which DX cluster filters are narrowing the list; hidden when none are
    /// 1:1 with _table's current rows (rebuilt every Rebuild() call) -
    /// same "look up the clicked row's real Spot without round-tripping
    /// through cell text" convention DxClusterPanel::_displayedSpots
    /// already uses.
    std::vector<hl2::dxcluster::Spot> _displayedSpots;
    // New-spot highlight (2026-10-05): every spot ever seen by key, and when each new one arrived (ms since epoch).
    std::unordered_set<std::string> _knownSpotKeys;
    std::unordered_map<std::string, qint64> _spotBirths;
    bool _seeded = false; // the first rebuild only records what is already there - nothing is "new" yet
    QTimer* _pulseTimer = nullptr;
};

} // namespace hl2::gui
