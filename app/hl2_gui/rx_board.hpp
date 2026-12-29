#pragma once

// The RX meters as one picture, in four layouts (8 December 2026), for the RX Meters window and the RX meters HUD. Drawn on a fixed
// 300 x 300 design and scaled evenly. "Classic" is not drawn here: it is the separate meters the window and HUD always had.

#include <deque>
#include <functional>

#include <QSize>
#include <QWidget>

class QMenu;

namespace hl2::gui {

enum class RxMeterLook { Classic = 0, Grouped = 1, SMeter = 2, History = 3, Health = 4 };

struct RxBoardData {
    int receiver = 1;          // whose signal strength it is; the ADC and AGC figures are the radio's input and RX1's AGC
    double signalDbm = -133;
    double audioDb = -60;
    double adcPeak = -120, adcAvg = -120, agcGain = -50, agcAvg = -125, agcPeak = -125;
};

/// "S7" or "S9 +10".
[[nodiscard]] QString SUnitText(double dbm);
[[nodiscard]] RxMeterLook SavedRxMeterLook();
[[nodiscard]] int SavedRxMeterReceiver();
/// The "Meter layout" and "Signal from" submenus. `changed` runs after a different layout has been saved.
void AddRxMeterLookMenu(QMenu& menu, std::function<void()> changed);
void SetRxMeterLookHandler(std::function<void()> handler);
void SetRxBoardSource(std::function<RxBoardData()> source);
/// `history` holds the signal strength over the last 30 seconds, oldest first.
void PaintRxBoard(QPainter& painter, const QSize& size, RxMeterLook look, const RxBoardData& data, const std::deque<double>& history);

class RxBoard : public QWidget {
public:
    static constexpr int kDesignWidth = 300;
    static constexpr int kDesignHeight = 300;
    static constexpr int kSampleMs = 100;
    static constexpr int kSamples = 30000 / kSampleMs;
    explicit RxBoard(QWidget* parent = nullptr);
    /// Some layouts end higher up than the tallest one: each is only as tall as what it draws.
    [[nodiscard]] static int DesignHeight(RxMeterLook look) {
        return look == RxMeterLook::Grouped || look == RxMeterLook::Classic ? 260 : kDesignHeight;   // a board draws Grouped for Classic
    }
    QSize sizeHint() const override { return {kDesignWidth, DesignHeight(SavedRxMeterLook())}; }
    /// Sets the height from the width and the layout, for a board that follows its width.
    void FitHeight();
    /// On a HUD: `full` is the height of the tallest layout, so that each layout keeps the same size of lettering.
    void SetHudHeight(int full);
    /// Told after the board has changed its own height on a HUD, so that the HUD can fit itself to it.
    void SetRefitHandler(std::function<void()> refit) { _refit = std::move(refit); }
    /// Another layout was picked: a board on a HUD takes that layout's height.
    void LookChanged();
    void SetFollowWidth(bool on) { _followWidth = on; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    std::deque<double> _history;
    int _receiver = 0;
    bool _followWidth = false;
    int _hudHeight = 0;   // 0 = not on a HUD
    std::function<void()> _refit;
};

} // namespace hl2::gui
