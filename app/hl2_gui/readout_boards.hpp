#pragma once

// Drawn looks for three more windows (9 December 2026): the antenna switch ports, the ATR-1000 tuner readout and the Stats scoreboard.
// Each board only draws what the window hands it, and a click does what a click on the window's own control does. "Classic" is the window
// as it was; the window hides its own controls while a drawn look is chosen.

#include <functional>
#include <vector>

#include <QString>
#include <QStringList>
#include <QWidget>

class QMenu;

namespace hl2::gui {

/// Shared by the three boards: the saved look (0 = classic) and the right-click "Look" submenu.
class LookChoice {
public:
    LookChoice(QString settingsKey, QStringList names) : _key(std::move(settingsKey)), _names(std::move(names)) {}
    void Load();
    [[nodiscard]] int Get() const { return _look; }
    bool Set(int look);   // true if it changed
    void AddMenu(QMenu& menu, const std::function<void(int)>& chosen) const;

private:
    QString _key;
    QStringList _names;
    int _look = 0;
};

// ---------------------------------------------------------------- antenna switch

struct PortTile {
    QString name;
    QString band;
    QString frequency;   // shown on the active port
    bool active = false;
    bool enabled = true;
};

class PortBoard : public QWidget {
public:
    explicit PortBoard(QWidget* parent = nullptr);
    std::function<std::vector<PortTile>()> source;
    std::function<void(int)> clicked;
    std::function<void(int)> rename;
    std::function<void()> lookChanged;
    [[nodiscard]] int Look() const { return _look.Get(); }
    void AddLookMenu(QMenu& menu);
    void Refresh() { update(); }

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    [[nodiscard]] int HitAt(const QPointF& at) const;
    LookChoice _look;
    std::vector<std::pair<QRectF, int>> _hits;
};

// ---------------------------------------------------------------- ATR-1000

struct AtrReading {
    bool connected = false;
    bool tuning = false;
    double watts = 0.0;
    double wattsMax = 200.0;
    double swr = 1.0;
    double swrMax = 3.0;
};

class AtrBoard : public QWidget {
public:
    explicit AtrBoard(QWidget* parent = nullptr);
    std::function<AtrReading()> source;
    std::function<void()> lookChanged;
    [[nodiscard]] int Look() const { return _look.Get(); }
    void AddLookMenu(QMenu& menu);
    void Refresh();   // called by the window's timer: the peak markers fall back by time, not by how often the widget is painted

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    LookChoice _look;
    double _peakWatts = 0.0;
    double _peakSwr = 1.0;
};

// ---------------------------------------------------------------- Stats

struct ScoreFigures {
    QString total, entitiesLabel, entities, today, qsl;
    QString awardTitle;      // "Ham confirmed"
    int awardWorked = 0;
    int awardTotal = 0;
};

class ScoreBoard : public QWidget {
public:
    explicit ScoreBoard(QWidget* parent = nullptr);
    void Set(const ScoreFigures& figures) { _figures = figures; update(); }
    std::function<void()> lookChanged;
    [[nodiscard]] int Look() const { return _look.Get(); }
    void AddLookMenu(QMenu& menu);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    LookChoice _look;
    ScoreFigures _figures;
};

} // namespace hl2::gui
