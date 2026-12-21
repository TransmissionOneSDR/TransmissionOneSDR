#pragma once

#include "meter_gradients.hpp"

#include <QColor>
#include <QElapsedTimer>
#include <QLinearGradient>
#include <QString>
#include <QStringList>
#include <QWidget>
#include <functional>
#include <limits>
#include <algorithm>

class QTimer;

namespace hl2::gui {

// Custom-drawn meter bar, 2026-08-13 - replaces the plain QProgressBar-based
// S-meter/Mic meter/DEXP gate bars: an orange label +
// bold current-value readout above a gradient fill bar, with a row of
// numeric scale ticks printed underneath spanning the meter's real min/max
// (not a bare 0-100% bar with no units). Values are real engineering units
// (dB, etc.) - the widget does the min/max-to-fill-fraction mapping itself,
// callers no longer have to pre-scale to a 0-100 percent int.
class MeterWidget : public QWidget {
    Q_OBJECT

public:
    explicit MeterWidget(QWidget* parent = nullptr);

    void SetLabel(const QString& label);
    void SetRange(double min, double max);
    /// What the meter measures, which picks its colours (see meter_gradients.hpp).
    void SetKind(MeterKind kind) { if (kind != _kind) { _kind = kind; update(); } }
    [[nodiscard]] MeterKind Kind() const { return _kind; }
    void SetValue(double value);
    /// Draws the whole meter bigger (fonts, bar and scale together); 1.0 = the normal size. Used for the RX1/RX2 signal readout.
    void SetUiScale(double scale);
    /// Puts the name on the left and the live reading on the right of the bar, in one row, instead of above it (the on-spectrum signal meter).
    void SetLabelsBeside(bool on);
    /// The size of the meter's name, as a percentage of the one title size all HUDs and meters start with. The meter's own scale does not
    /// change it: a large and a small meter have names of the same size.
    void SetTitlePercent(int percent);
    [[nodiscard]] int TitlePercent() const { return _titlePercent; }
    // printf-style format applied to both the top-right live value and each
    // scale tick, e.g. "%.1f dB" or "%.0f%%". Ignored once a custom
    // formatter (below) is set.
    void SetValueFormat(const QString& format);
    // Overrides SetValueFormat for both the top-right live value and every
    // scale tick, 2026-08-13 - real reference S-meter parity needs this: it
    // displays "S9+20", not a raw dBm number, a real per-value text lookup
    // that a single printf format string can't express. Pass an empty
    // std::function to fall back to SetValueFormat again.
    void SetValueFormatter(std::function<QString(double)> formatter);
    void SetTickCount(int count);
    // Peak-hold marker on ANY style that draws a bar (2026-10-08, user: "add a peak hold marker to each meter" on the TX meters): a thin
    // line that jumps to each new peak, stays put for `holdMs`, then falls back to the live reading. The Peak-Hold Bar and Analog Needle
    // styles already draw their own; this adds the marker to the others and does nothing for those two.
    void SetPeakHoldMarker(bool enabled, int holdMs = 1500);

    // Sticky peak marker (2026-10-20, user: a peak level marker on the mic meter in every meter design): an amber marker at the highest
    // value fed to it, which stays put after the signal stops so the level can be read and the gain set. FeedStickyPeak is called with
    // the true peak while transmitting; the marker starts again on the first feed after a pause of 1.5 s (the next transmission) or
    // when the meter is clicked. Shown in every style, and as "pk" beside the live reading.
    void SetStickyPeakMarker(bool enabled);
    void FeedStickyPeak(double value);
    void ResetStickyPeak();

    // Colour zones (2026-10-21, custom meters): above `warnAbove` the reading turns amber, above `alarmAbove` red, with a thin frame of the same
    // colour round the meter, in every style. Pass NaN for a limit that is not wanted.
    void SetZones(double warnAbove, double alarmAbove) { _warnAbove = warnAbove; _alarmAbove = alarmAbove; update(); }

    // Over-level warning (2026-11-22, user: a visual effect on the TX microphone meter when the level goes over what the TX Mic Wizard recommends). A thin green marker shows the
    // `recommended` level; every peak fed to FeedStickyPeak (the true peak while transmitting) above it sets off a glow round the meter for about a second and a half, fading out,
    // amber just over the recommended level and red over `tooHot`, and the reading says OVER while it lasts. Pass NaN for both to switch it off.
    enum class OverLevel { None, Over, TooHot };
    void SetPeakLimits(double recommended, double tooHot);
    [[nodiscard]] OverLevel CurrentOver() const;   // what the glow is showing now (None once it has faded)

    [[nodiscard]] double Value() const { return _value; }

    // Text font of the meter (2026-10-20, custom meters / HUD): family (empty = the default Segoe UI) and weight. The size is the meter's
    // overall scale (SetUiScale), which grows the text and the bar together.
    void SetFontFamily(const QString& family) { _fontFamily = family; update(); }
    void SetFontBold(bool bold) { _fontBold = bold; update(); }
    // Per-meter style (2026-10-20, custom meters): empty = the app-wide meter style; text outline keeps the text readable over the spectrum.
    void SetStyleOverride(const QString& style);   // a style that is not offered counts as empty
    void SetTextOutline(bool on) { _textOutline = on; update(); }
    // A translucent dark panel behind the whole meter (0-80 percent), so text stays readable over a bright spectrum or waterfall (HUDs).
    void SetBacking(int percent) { _backingPercent = std::clamp(percent, 0, 80); update(); }
    [[nodiscard]] static QStringList AvailableStyles();
    [[nodiscard]] double Min() const { return _min; }
    [[nodiscard]] double Max() const { return _max; }

    // Per-instance accent override, 2026-09-17 (user: "add a tab so each
    // rx has the choice of accent colours") - empty (the default) means
    // "follow the app-wide preset", exactly this widget's original
    // behavior; RX1/RX2's own S-meter instances get their own
    // independently-chosen preset name here instead, from Rx1Window/
    // Rx2Window::BuildUi - see theme.hpp's own AccentColor() remarks for
    // the shared mechanism this passes straight through to.
    void SetAccentPresetOverride(const QString& presetName) { _accentPresetOverride = presetName; }

    QSize sizeHint() const override;

    /// The gradient currently selected for the meters (Settings > Display > Appearance > Meters Gradient), `width` pixels wide.
    static QLinearGradient CurrentMeterGradient(int width);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;

private:
    QString FormatValue(double value) const;
    [[nodiscard]] QColor ZoneColor() const;   // amber / red while the value is past a limit, otherwise invalid
    int _backingPercent = 0;
    double _warnAbove = std::numeric_limits<double>::quiet_NaN();
    double _alarmAbove = std::numeric_limits<double>::quiet_NaN();
    QString ValueText() const;   // the live reading, with the sticky peak after it when that marker is on
    double FillFraction() const;
    QLinearGradient GetMeterGradient(int width) const;
    // Meter style choice, 2026-08-29 (user: "different styled meters... but
    // a choice of styles to select", applied the same everywhere) - reads
    // qApp->property("MeterStyle") at paint time, same live-apply
    // convention SettingsWindow's Meters Gradient combo already uses (see
    // GetMeterGradient). Three real looks, not just recolors: the original
    // bar stays the default so nothing already on screen changes unless
    // the user picks something else.
    void PaintBarStyle(QPainter& p, int w, int gaugeTop, int gaugeHeight) const;
    void PaintPeakHoldBarStyle(QPainter& p, int w, int gaugeTop, int gaugeHeight) const;
    void PaintAnalogNeedleStyle(QPainter& p, int w, int gaugeTop, int gaugeHeight, bool showPeakGhost) const;
    void PaintLedSegmentsStyle(QPainter& p, int w, int gaugeTop, int gaugeHeight) const;
    void PaintDotRowStyle(QPainter& p, int w, int gaugeTop, int gaugeHeight) const;
    // Arc gauges and the old CB-radio meter (2026-11-22, user): a filled half-circle arc (with a white peak tick in the Peak Hold form), and a backlit meter face with a printed scale, a red
    // zone and a black needle, as on the S / RF meters of old CB sets, in four lamp colours.
    void PaintArcStyle(QPainter& p, int w, int gaugeTop, int gaugeHeight, bool showPeak) const;
    void PaintVintageCbStyle(QPainter& p, int w, int gaugeTop, int gaugeHeight, int lamp, bool showPeak) const;
    void PaintNeedleDialStyle(QPainter& p, int w, int gaugeTop, int gaugeHeight, bool vintage) const;   // the two needle dials (2026-12-21): dark face, cream face
    bool DrawScaleMarker(QPainter& p, const QString& style, int w, int gaugeTop, int gaugeHeight, double frac, const QColor& colour, double lengthFactor) const;   // false for the bar styles
    QString EffectiveStyle() const;
    void DrawText(QPainter& p, const QRect& rect, int flags, const QString& text) const;
    // Interpolates the gradient's own stops at fill-fraction `t` (0-1) -
    // used to color the needle style's zone arc and each LED segment so a
    // given reading is the same color regardless of which style is active.
    static QColor SampleGradientColor(const QLinearGradient& grad, double t);
    // Shared by the Bar and LED Segments styles - identical scale-tick row
    // (same overlap-avoidance logic), factored out rather than duplicated.
    void PaintScaleTicks(QPainter& p, int w, int tickTop) const;
    // Peak-hold tracking, 2026-08-29 (user asked for a peak-hold bar and a
    // needle-with-peak-ghost style) - real-time-based decay computed at
    // paint time from a QElapsedTimer, not a per-widget QTimer/tick: this
    // widget can exist in large numbers (every meter in the app shares
    // this one class) and the host app already repaints every meter
    // frequently via its own meter-update cadence, so no extra timer is
    // needed to animate the decay. Classic VU-meter shape: freezes at the
    // new peak for kPeakHoldMs, then falls linearly back down to the
    // CURRENT reading over kPeakDecayMs - never below it.
    double PeakFillFraction() const;

    MeterKind _kind = MeterKind::None;
    QString _label;
    double _min = 0.0;
    double _max = 100.0;
    double _value = 0.0;
    QString _valueFormat = "%.1f";
    std::function<QString(double)> _formatter;
    int _tickCount = 6;
    double _peakValue = 0.0;
    bool _peakInitialized = false;
    bool _peakMarker = false;
    qint64 _peakHoldMs = 500;
    QElapsedTimer _peakTimer;
    double _limitRecommended = std::numeric_limits<double>::quiet_NaN();
    double _limitTooHot = std::numeric_limits<double>::quiet_NaN();
    OverLevel _overLevel = OverLevel::None;
    bool _overActive = false;
    QElapsedTimer _overClock;
    QTimer* _overTimer = nullptr;   // repaints the fading glow (made the first time it is needed)
    static constexpr qint64 kOverGlowMs = 1500;
    bool _stickyPeak = false;
    bool _stickyInit = false;
    double _stickyValue = 0.0;
    QElapsedTimer _stickyLastFeed;
    // Empty = follow the app-wide accent preset - see SetAccentPresetOverride's own remarks.
    QString _accentPresetOverride;
    double _uiScale = 1.0;
    bool _labelsBeside = false;
    int _titlePercent = 100;
    [[nodiscard]] QFont TitleFont() const;        // sized in the meter's scaled units
    [[nodiscard]] int TitleRowHeight() const;     // in the same units: 16, or more for a large name
    [[nodiscard]] int HeightUnits(int base) const { return base + (_labelsBeside ? 0 : TitleRowHeight() - 16); }
    QString _fontFamily;
    bool _fontBold = true;
    QString _styleOverride;
    bool _textOutline = false;
};

} // namespace hl2::gui
