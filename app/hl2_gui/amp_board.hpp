#pragma once

// The amplifier panel in four layouts (8 December 2026), for the Amplifier window and the Amplifier HUD. Each is drawn on a fixed design
// and scaled evenly. It reads and commands the amplifier only through HudAmplifierHooks, the same commands the window's buttons use.
// "Classic" is not drawn here: it is the panel as it was.

#include <functional>
#include <vector>

#include <QElapsedTimer>
#include <QRectF>
#include <QWidget>

#include "custom_meter_source.hpp"

class QMenu;

namespace hl2::gui {

enum class AmpLook { Classic = 0, FrontPanel = 1, Dial = 2, Strip = 3, Safety = 4 };

[[nodiscard]] AmpLook SavedAmpLook();
/// The "Amplifier layout" submenu. `changed` runs after a different layout has been saved.
void AddAmpLookMenu(QMenu& menu, std::function<void()> changed);

class AmpBoard : public QWidget {
public:
    enum Action { Operate = 1, Follow, Clear, BandMenu, GainMenu, Band = 100, Gain = 200 };
    struct Button {
        QRectF rect;   // in design coordinates
        int action = 0;
    };

    AmpBoard(std::function<HudAmplifierHooks()> hooks, QWidget* parent = nullptr);
    [[nodiscard]] static QSize DesignSize(AmpLook look);
    /// Draws one layout on its design and returns where its buttons are.
    static std::vector<Button> Paint(QPainter& painter, AmpLook look, const HudAmplifierState& state, double peakWatts);
    QSize sizeHint() const override { return DesignSize(SavedAmpLook()); }
    /// Takes the height that goes with the width (the layouts differ in shape).
    void FitHeight();
    /// This board is the Amplifier window's own (not a HUD's), so it fits that window's height too.
    void SetInWindow() { _inWindow = true; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    [[nodiscard]] double Scale() const;
    [[nodiscard]] int ActionAt(const QPointF& position) const;
    void Run(int action);

    std::function<HudAmplifierHooks()> _hooks;
    std::vector<Button> _buttons;
    int _pressed = 0;
    bool _inWindow = false;
    double _peak = 0.0;
    QElapsedTimer _peakAge;
};

} // namespace hl2::gui
