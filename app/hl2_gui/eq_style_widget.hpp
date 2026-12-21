#pragma once

#include <QWidget>
#include <functional>
#include <vector>

class QTimer;

class QSpinBox;
class QDoubleSpinBox;
class QAbstractSpinBox;

namespace hl2::gui {

// EqStyleWidget (2026-10-09, user: "can we have all of these with a user selectable one that they like"): the receiver Graphic EQ drawn in
// one of nine modern looks, all showing and editing the same band gains. It works directly on the real band spin boxes, so dragging here
// is exactly as live as using the spin box itself.
//
// Editing: press or drag on a band to set its gain (knobs: drag up or down), mouse wheel nudges the band under the pointer by 1 dB, and
// double-click puts a band back to 0 dB. Nothing is editable while the band spin boxes are disabled (radio not connected).
class EqStyleWidget : public QWidget {
    Q_OBJECT

public:
    enum class Style { SmoothCurve, LedBars, Faders, ColourBars, ProCurve, PillSliders, Knobs, MirroredBars, LedColumns };   // saved by number: add at the end

    explicit EqStyleWidget(QWidget* parent = nullptr);

    void SetFrequencies(const std::vector<double>& freqHz);
    void SetSpins(const std::vector<QSpinBox*>& gains);
    void SetSpins(const std::vector<QDoubleSpinBox*>& gains);   // the TX EQ keeps its gains in double spin boxes
    void SetStyle(Style style);
    // Animation (2026-10-09): bands glide to new values, and (when a level source is set) show how loud the received audio is in each band.
    // The level source returns one dBFS-like value per band; the active callback is told when the levels are being watched (or not), so the
    // audio side only measures while this view is visible and animating.
    void SetLevelSource(std::function<std::vector<double>()> levels, std::function<void(bool)> active);
    void SetAnimate(bool on);   // Low power mode (qApp property LowPowerMode) overrides this to off
    void ReapplyLowPower() { SetAnimate(_animateWanted); }
    /// On a HUD: the panel behind the EQ follows the group's Backing (0-80 percent black; -1 = the normal faint panel).
    void SetHudBacking(int percent) { _hudBacking = percent; update(); }
    /// On a HUD: everything (text, bars, margins) is drawn at this scale, with the plot filling the width, so the EQ grows and shrinks as a whole.
    void SetViewScale(double scale) { _viewScale = std::clamp(scale, 0.4, 4.0); update(); }
    /// The scale always covers the whole range of the gains, so any value can be clicked (the CFC window). Otherwise it starts at 12 dB
    /// and grows when a band needs more.
    void SetFullScale(bool on) { _fullScale = on; update(); }
    /// LED columns in a small space (the audio interface panel): narrow margins, every third frequency and no figures.
    void SetCompact(bool on) { _compact = on; update(); }
    void SetGradientFills(bool on);   // fade the filled shapes (curve area, bars, sliders) instead of flat colour
    [[nodiscard]] Style CurrentStyle() const { return _style; }

    static const char* StyleName(Style style);
    static constexpr int kStyleCount = 9;

    [[nodiscard]] QSize minimumSizeHint() const override { return {420, 220}; }
    [[nodiscard]] QSize sizeHint() const override { return {640, 320}; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    [[nodiscard]] int BandAtX(double x) const;
    [[nodiscard]] int KnobAt(const QPointF& pos) const;
    [[nodiscard]] QRectF PlotRect() const;
    [[nodiscard]] double GainAt(size_t i) const;
    [[nodiscard]] double MinGain() const;
    [[nodiscard]] double MaxGain() const;
    [[nodiscard]] double DisplayRange() const;
    // The foot of the scale: zero for gains that only go up (the CFC compression), otherwise as far below zero as above it.
    [[nodiscard]] double LowestShown(double range) const { return MinGain() >= 0.0 ? 0.0 : -range; }
    [[nodiscard]] QPointF KnobCentre(int i) const;
    [[nodiscard]] double KnobRadius() const;
    void SetGain(int band, double dB);
    [[nodiscard]] bool Editable() const;
    [[nodiscard]] QString FreqLabel(size_t i) const;

    std::vector<double> _freqHz;
    std::vector<QAbstractSpinBox*> _spins;
    Style _style = Style::SmoothCurve;
    bool _gradient = false;
    bool _fullScale = false;
    bool _compact = false;
    int _hudBacking = -1;
    double _viewScale = 1.0;
    [[nodiscard]] double LogicalWidth() const { return width() / _viewScale; }
    [[nodiscard]] double LogicalHeight() const { return height() / _viewScale; }
    bool _animate = false;         // effective: asked for, and not overridden by Low power mode
    bool _animateWanted = false;   // what the EQ's own Animate tick box asked for
    QTimer* _timer = nullptr;
    std::vector<double> _shown;    // the gains as drawn while animating (they glide toward the real values)
    std::vector<double> _levels;   // latest band levels, dB
    std::vector<int> _pictured;    // what the last animated picture showed, so an unchanged one is not drawn again
    [[nodiscard]] std::vector<int> Pictured() const;
    std::function<std::vector<double>()> _levelSource;
    std::function<void(bool)> _activeCallback;
    void Tick();
    void UpdateTimer();
    [[nodiscard]] double ShownAt(size_t i) const;
    int _dragBand = -1;
    double _dragStartY = 0.0;
    double _dragStartGain = 0.0;
};

} // namespace hl2::gui
