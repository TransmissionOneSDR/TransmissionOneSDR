#pragma once

#include <array>
#include <functional>
#include <vector>

#include <QColor>
#include <QString>
#include <QWidget>

/// A desktop-audio-interface style panel for a HUD (user, 2026-12-14). Left to right: XLR input 1, its gain with 48V and
/// Mon under it, XLR input 2 with the same, the equalisers side by side on the screen (In 1, In 2, Out 1, Out 2), the volume
/// knob, and a small phones dial over the headphone jack. The app joins an interface's inputs into one microphone signal
/// and sends the receive audio to both speakers alike, so In 1 and In 2 share the TX equaliser and Out 1 and Out 2 the
/// receive one. The sockets are only drawn; the knobs are the app's own controls.
class QMenu;

namespace hl2::gui {

class EqStyleWidget;
struct MetalLook;

/// One knob: a second handle on a control the app already has.
struct PanelKnob {
    QString label;
    QString suffix;
    std::function<double()> value, minimum, maximum;
    double step = 1.0;
    std::function<void(double)> set;
    std::function<bool()> enabled;   // none = always
};

struct PanelSwitch {
    QString label;
    std::function<bool()> on;
    std::function<void()> toggle;
    std::function<bool()> enabled;   // none = always
    QColor led{53, 217, 107};        // its lamp, lit while on
};

/// The two panels: the one with the equaliser screen, and the small one without (user, 2026-12-14: black with a red
/// outline round the face, and a small round direct monitor button above the headphone socket).
enum class PanelStyle { Screen, Solo };

struct InterfacePanelHooks {
    std::vector<PanelKnob> knobs;        // gain 1, gain 2, volume, then phones (screen panel only)
    std::vector<PanelSwitch> switches;   // screen: two under gain 1, two under gain 2. Solo: 48V, Air, Inst, Direct
    std::function<void(EqStyleWidget*, int kind)> bindEq;   // 3 RX1, 4 RX2, 5 TX, as the HUD equalisers
    std::function<int()> receiver;   // 1 or 2, the receiver the panel is over, asked again as it may change; none = RX1
};

class InterfacePanel : public QWidget {
public:
    static constexpr int kWidth = 760, kSoloWidth = 520, kHeight = 220;   // the drawing's own size; scaled to the space given

    explicit InterfacePanel(InterfacePanelHooks hooks, QWidget* parent = nullptr, PanelStyle style = PanelStyle::Screen);
    [[nodiscard]] int DesignWidth() const { return _style == PanelStyle::Solo ? kSoloWidth : kWidth; }

    /// The brushed aluminium choices, for the panel's own right-click menu (a HUD's).
    void FillMenu(QMenu& menu) const;
    [[nodiscard]] QString MetalPrefix() const;   // where this style's colours are saved

    /// Where a knob or a switch is, in widget pixels.
    [[nodiscard]] QRectF KnobRect(int knob) const;
    [[nodiscard]] QRectF SwitchRect(int index) const;
    /// One of the input (transmit) equalisers, or of the output (receive) ones. 0 is number 1, 1 number 2.
    [[nodiscard]] EqStyleWidget* Equaliser(bool input, int number) const { return _eqs[static_cast<size_t>((input ? 0 : 2) + number)]; }

    [[nodiscard]] QSize sizeHint() const override { return {DesignWidth(), kHeight}; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    [[nodiscard]] double Scale() const;
    [[nodiscard]] int KnobCount() const;
    [[nodiscard]] QPointF KnobCentre(int knob) const;   // these three in the drawing's own units
    [[nodiscard]] double KnobRadius(int knob) const;
    [[nodiscard]] QRectF SwitchArea(int index) const;
    [[nodiscard]] QPointF Origin() const;
    [[nodiscard]] QRectF Placed(const QRectF& drawing) const;
    [[nodiscard]] int KnobAt(const QPointF& pos) const;
    [[nodiscard]] bool Usable(int knob) const;
    void Turn(int knob, double value);
    void PlaceEqualisers();
    EqStyleWidget* MakeEqualiser(int kind);
    [[nodiscard]] QString Shown() const;   // what the knobs and lamps say, to redraw only on a change

    void FollowReceiver();   // binds the Out equalisers again when the panel moves to the other receiver
    [[nodiscard]] int Receiver() const { return _hooks.receiver && _hooks.receiver() == 2 ? 2 : 1; }
    int _receiver = 1;
    InterfacePanelHooks _hooks;
    PanelStyle _style = PanelStyle::Screen;
    std::array<EqStyleWidget*, 4> _eqs{};   // In 1, In 2, Out 1, Out 2
    QString _drawn;
    int _dragKnob = -1;
    double _dragY = 0.0, _dragValue = 0.0;
};

} // namespace hl2::gui
