#pragma once

// The TX meters as one picture, in four layouts (8 December 2026). The same widget is used by the TX Meters window and the TX meters HUD.
// It is drawn on a fixed 300 x 360 design and scaled evenly, so it keeps its proportions at any size. "Classic" is not drawn here: it is
// the separate meters the window and HUD always had.

#include <functional>

#include <QSize>
#include <QWidget>

class QMenu;

namespace hl2::gui {

enum class TxMeterLook { Classic = 0, Grouped = 1, Chain = 2, Big = 3, Dials = 4 };

struct TxBoardData {
    double mic = -30, eq = -30, leveler = -30, levelerGain = 0, cfcAvg = -30, cfcComp = 0, comp = -30, alc = -30, alcComp = 0;
    double watts = 0, swr = 1.0;
};

[[nodiscard]] TxMeterLook SavedTxMeterLook();
/// The "Meter layout" submenu. `changed` runs after a different layout has been saved.
void AddTxMeterLookMenu(QMenu& menu, std::function<void()> changed);
/// Also run after every change of layout, wherever it was made: the HUD side swaps its contents here.
void SetTxMeterLookHandler(std::function<void()> handler);
/// Where every board reads its values from; set by the TX Meters window, cleared when it goes.
void SetTxBoardSource(std::function<TxBoardData()> source);
void PaintTxBoard(QPainter& painter, const QSize& size, TxMeterLook look, const TxBoardData& data);

class TxBoard : public QWidget {
public:
    static constexpr int kDesignWidth = 300;
    static constexpr int kDesignHeight = 360;
    explicit TxBoard(QWidget* parent = nullptr);
    /// Some layouts end higher up than the tallest one: each is only as tall as what it draws.
    [[nodiscard]] static int DesignHeight(TxMeterLook look) {
        if (look == TxMeterLook::Grouped) return 324;
        if (look == TxMeterLook::Big) return 348;
        return look == TxMeterLook::Dials ? 336 : kDesignHeight;
    }
    QSize sizeHint() const override { return {kDesignWidth, DesignHeight(SavedTxMeterLook())}; }
    /// Sets the height from the width and the layout, for a board that follows its width.
    void FitHeight();
    /// In a window the board's height follows its width; a HUD sets the height itself.
    void SetFollowWidth(bool on) { _followWidth = on; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    bool _followWidth = false;
};

} // namespace hl2::gui
