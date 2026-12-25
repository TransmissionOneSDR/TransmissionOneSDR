#pragma once

#include <QDateTime>
#include <QImage>
#include <QMainWindow>
#include <QWidget>
#include <optional>
#include <vector>

#include "hl2/logbook/heard_report.hpp"

class QCloseEvent;
class QContextMenuEvent;
class QComboBox;
class QLabel;
class QLineEdit;
class QCheckBox;
class QNetworkAccessManager;
class QNetworkReply;
class QPushButton;
class QShowEvent;
class QTableWidget;
class QTimer;

namespace hl2::gui {

/// World map of where the reports came from: the home station and one dot per receiving station, joined by arcs.
class HeardMapWidget : public QWidget {
    Q_OBJECT

public:
    struct Point {
        double lat = 0.0, lon = 0.0;
        int snr = 0;
        bool hasSnr = false;
        QString label;
        QString band;   // "20m" style, may be empty
        double km = 0.0, bearing = 0.0;   // from home, when home is known
    };

    explicit HeardMapWidget(QWidget* parent = nullptr);
    void SetHome(std::optional<std::pair<double, double>> home);
    void SetPoints(std::vector<Point> points);
    /// Reports per band over every report shown, with or without a position (the band summary look uses these for its counts).
    void SetBandCounts(std::vector<std::pair<QString, int>> counts);
    /// 0 world map, 1 reach rings (distance rings around you, bearing as direction), 2 band summary. Right-click. Remembered (heard/look).
    void SetLook(int look);
    [[nodiscard]] int Look() const { return _look; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    void PaintRings(QPainter& p);
    void PaintBands(QPainter& p);
    int _look = 0;
    std::vector<std::pair<QString, int>> _bandCounts;
    QImage _terrain;
    std::optional<std::pair<double, double>> _home;
    std::vector<Point> _points;
};

/// View > Where I'm Heard: who has received this station lately, from PSK Reporter's public reception reports (FT8, FT4, WSPR and the
/// other modes it collects), listed and plotted. Only the callsign typed in the box is sent, and only when Refresh runs (or the optional
/// automatic refresh, which is at most once every five minutes - PSK Reporter asks for no more).
class HeardWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit HeardWindow(QWidget* parent = nullptr);

    // For the Where I'm Heard HUD.
    [[nodiscard]] int RowCount() const;                         // the lines the table is showing
    [[nodiscard]] QStringList RowCells(int row) const;          // every column, in the table's order
    [[nodiscard]] QString StatusText() const;
    [[nodiscard]] QString RefreshText() const;                  // the Refresh button's label (it counts down)
    void RefreshNow();
    void HudHeartbeat();   // called while the HUD is on screen: the countdown and "Refresh every 5 minutes" keep running

protected:
    void showEvent(QShowEvent* event) override;

public:
    void ReloadHome();   // the home location was changed in Settings

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void Refresh(bool manual);
    void OnFinished(QNetworkReply* reply);
    void Rebuild();
    void UpdateRefreshButton();

    QLineEdit* _callEdit = nullptr;
    QComboBox* _periodCombo = nullptr;
    QComboBox* _bandCombo = nullptr;
    QCheckBox* _autoCheck = nullptr;
    QPushButton* _refreshButton = nullptr;
    QLabel* _status = nullptr;
    QTableWidget* _table = nullptr;
    HeardMapWidget* _map = nullptr;
    QNetworkAccessManager* _network = nullptr;
    QTimer* _timer = nullptr;
    std::vector<hl2::logbook::HeardReport> _reports;
    QDateTime _lastFetch;
    QDateTime _hudSeen;   // when the HUD last asked
    bool _fetching = false;
};

} // namespace hl2::gui
