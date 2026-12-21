#pragma once

#include "system_monitor_math.hpp"

#include <QElapsedTimer>
#include <QWidget>
#include <cstdint>
#include <deque>
#include <functional>

class QMenu;
class QTimer;

namespace hl2::gui {

/// What the radio connection has counted so far.
struct RadioTraffic {
    bool connected = false;
    std::uint64_t packets = 0;   ///< receive packets since connecting
    std::uint64_t lost = 0;      ///< gaps in their numbering
};

/// Where the radio's figures come from, for the window and the HUD alike.
void SetSystemMonitorRadioSource(std::function<RadioTraffic()> source);

/// The monitor itself, drawn in one piece so that it works at any width, in its window and on a HUD. Reads once a second, only while on screen.
class SystemMonitorView : public QWidget {
public:
    explicit SystemMonitorView(QWidget* parent = nullptr);

    /// The right-click choices: which parts are shown, and the graphs.
    void FillMenu(QMenu& menu);
    void SetHud(bool hud) { _hud = hud; }
    [[nodiscard]] int PreferredHeight() const;
    /// A part was shown or hidden, here or on another copy.
    std::function<void()> layoutChanged;
    std::function<void(QMenu&)> extraMenu;

protected:
    void paintEvent(QPaintEvent*) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    struct Parts {
        bool cpu = true, network = true, radio = true, graphs = true;
        bool operator==(const Parts&) const = default;
    };
    struct Reading {
        CpuReading cpu;
        std::uint64_t netIn = 0, netOut = 0;
        RadioTraffic radio;
    };
    [[nodiscard]] static Parts SavedParts();
    [[nodiscard]] static Reading Read();
    [[nodiscard]] int RowHeight() const;
    void Tick();
    void Apply();

    Parts _parts;
    Reading _last;
    QElapsedTimer _since;
    QTimer* _timer = nullptr;
    std::deque<double> _cpuApp, _cpuWhole, _down, _up;
    double _packetRate = 0.0;
    bool _hud = false;
    bool _read = false;
};

/// View > CPU and Network Monitor.
class SystemMonitorWindow : public QWidget {
public:
    explicit SystemMonitorWindow(QWidget* parent = nullptr);
    [[nodiscard]] SystemMonitorView* View() const { return _view; }

protected:
    void hideEvent(QHideEvent* event) override;

private:
    SystemMonitorView* _view = nullptr;
};

} // namespace hl2::gui
