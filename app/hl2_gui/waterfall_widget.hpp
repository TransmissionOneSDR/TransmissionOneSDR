#pragma once

#include <array>
#include <vector>

#include <QElapsedTimer>
#include <QString>

#include <QImage>
#include <QWidget>


class QMouseEvent;
class QPainter;
class QWheelEvent;

namespace hl2::gui {

/// Renders a scrolling color-mapped waterfall from the SAME pixel array
/// SpectrumWidget draws as a line - no separate data source, no second
/// SpectrumAnalyzer tap, just a different rendering of
/// hl2::wdsp::SpectrumAnalyzer::GetPixels' own output. Each new pixel
/// frame becomes one new row at the top; older rows scroll down and
/// eventually fall off the bottom (a fixed-height history buffer, not an
/// unbounded log). First-pass scope: no zoom/pan yet, standard SDR
/// heat-map palette (black -> blue -> cyan -> green -> yellow -> red ->
/// white) - a conventional, widely-recognized gradient, NOT pixel-matched
/// to any specific reference app's exact color stops (unlike the
/// SetAnalyzer parameters themselves, which are a known-good reference implementation's own real
/// values - see SpectrumAnalyzer's own remarks).
class WaterfallWidget : public QWidget {
    Q_OBJECT

public:
    explicit WaterfallWidget(QWidget* parent = nullptr);

    /// Pushes one new pixel frame (dB-scaled amplitude, WDSP's own
    /// GetPixels output) as the newest row, scrolling older rows down.
    /// `pixels` may vary in length call to call - the internal image is
    /// (re)sized to match whenever the width changes. When auto-level is
    /// enabled (see SetAutoLevelEnabled), also updates the color low/high
    /// levels from this same frame's own noise floor estimate before
    /// rendering the row.
    void PushRow(const std::vector<float>& pixels);

    /// Manually sets the color-mapping dB range - real live reference
    /// defaults are lowDb=-130, highDb=-80 (Setup > Display > RX1 >
    /// Waterfall, "Low Level"/"High Level"), NOT this class's own
    /// original placeholder -140/0 (kept only as this method's own
    /// fallback default below). Has no effect while auto-level is
    /// enabled (it overwrites these every row).
    void SetColorLevels(float lowDb, float highDb);
    /// Empties the picture (the next row starts it again).
    void Clear() {
        _image = QImage();
        update();
    }
    [[nodiscard]] float LowDb() const { return _lowDb; }
    [[nodiscard]] float HighDb() const { return _highDb; }
    [[nodiscard]] bool AutoLevelEnabled() const { return _autoLevelEnabled; }

    /// Waterfall AGC, 2026-08-07 - found via a live reference Setup dialog
    /// audit (Setup > Display > RX1, "Waterfall AGC" checkbox, confirmed
    /// checked in the user's own live config). real reference's own exact
    /// algorithm isn't available this session (no source access) - this
    /// is a reasonable, real-time noise-floor-tracking auto-level, NOT
    /// pixel-matched to a known-good reference implementation's own internal implementation (same
    /// "conventional, not reference-matched" caveat this class's own
    /// color palette already carries). When enabled, each new row's own
    /// ~10th-percentile pixel value estimates the noise floor, offset by
    /// `agcOffsetDb` (real live reference default 0.0, "AGC Offset" field),
    /// exponentially smoothed so the color scale doesn't jump every
    /// frame; the low/high SPAN stays fixed at the real live reference
    /// default range (50dB, matching -130..-80) rather than also being
    /// auto-derived.
    void SetAutoLevelEnabled(bool enabled, float agcOffsetDb = 0.0f);

    /// Real bug fix, 2026-08-21 (user: "when i drag it there is no
    /// difference" - re the AGC Level slider driving agcOffsetDb above).
    /// PushRow bakes each row's COLOR into `_image` at push time and never
    /// revisits it - changing _lowDb/_highDb only affected brand-new rows
    /// trickling in at the top, and even those took ~1-1.5s to visibly
    /// shift (kAutoLevelSmoothingAlpha's own exponential ease-in). Against
    /// the 200-row bulk of ALREADY-scrolled, unaffected history below it,
    /// that read as "nothing happens". Fixed by ALSO keeping the raw dB
    /// value behind every pixel (`_dbHistory`, parallel to `_image`), so a
    /// genuine offset CHANGE (not just re-passing the same value) can
    /// snap the color window straight to its new position and recolor
    /// the WHOLE existing waterfall from that raw data immediately - see
    /// RecolorAllRows's own remarks - instead of waiting for auto-level's
    /// gradual per-row drift to slowly repaint it one new row at a time.

    /// Tuning step, 2026-08-15 - same real control/reasoning as
    /// SpectrumWidget::SetBaseStepHz (deliberately duplicated logic, see
    /// this class's own FrequencyStepRequested remarks below for why).
    void SetBaseStepHz(double hz) { _baseStepHz = hz; }

    /// Waterfall floor color, 2026-08-21 (real reference Waterfall field "Low
    /// Color") - the palette's bottom stop is a live qApp property (see
    /// DbToColor's own remarks, waterfall_widget.cpp), so a Settings > Display
    /// color picker needs a way to make ALREADY-baked rows pick up a new
    /// choice immediately, not just brand-new ones - same "existing
    /// history never gets revisited automatically" issue SetAutoLevelEnabled's
    /// own 2026-08-21 fix already solved for AGC Level. Public wrapper
    /// around the same RecolorAllRows this class already uses internally.
    void RefreshPalette() { RecolorAllRows(); }

    /// RX2 own colour tabs, 2026-09-22 - matches SpectrumWidget/OpenGLSpectrumRenderer/QRhiSpectrumRenderer's own
    /// SetIsRx2 exactly: this instance reads its own Waterfall Gradient/Floor Color settings, following RX1's
    /// until it is explicitly set for RX2.
    void SetIsRx2(bool rx2) { _isRx2 = rx2; RecolorAllRows(); }

signals:
    /// Mouse wheel tuning, 2026-08-08 - real user report: scrolling over
    /// THIS widget (the taller, more-often-hovered half of the combined
    /// spectrum+waterfall "panafall" display) did nothing, since only
    /// SpectrumWidget's own trace strip above it ever had a wheelEvent
    /// override - a real, narrow-scope gap, not the deeper "does the
    /// radio actually retune" question raised the same day. Same
    /// step-size/sign convention as SpectrumWidget::FrequencyStepRequested
    /// (see that signal's own remarks) - MainWindow connects both signals
    /// to the SAME OnSpectrumFrequencyStepRequested slot.
    void FrequencyStepRequested(int numSteps, double stepHz);
    /// The left button is being dragged up or down: slide the level scale. `dyPixels` is measured from the press (down is positive); `begin` marks the first call of a drag.
    void ScaleDragged(int dyPixels, bool begin);

protected:
    void paintEvent(QPaintEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    void RecolorAllRows();

    int _pressX = 0;
    int _pressY = 0;
    bool _pressed = false;
    bool _scaleDragging = false;
    const std::array<QRgb, 1024>& PaletteLut();

    bool _isRx2 = false; // this instance draws RX2: use RX2's own Waterfall Gradient/Floor Color settings

    QImage _image;
    double _baseStepHz = 1000.0;

    // Raw dB history, parallel to `_image`, row-major (row 0 = newest,
    // same layout/scroll direction as `_image` itself) - see
    // SetAutoLevelEnabled's own 2026-08-21 remarks for why this exists.
    std::vector<float> _dbHistory;

    // Ring buffer (perf, 2026-11-06): the newest row lives at image row _head, older rows follow (wrapping), so a new row is written in place
    // instead of memmove-ing the whole image and the dB history every row.
    int _head = 0;
    std::vector<float> _sortScratch;   // reused by the auto-level percentile (no allocation per row)
    // Cached palette: rebuilt only when its settings change (or every 500 ms, to pick up an edited custom gradient).
    std::array<QRgb, 1024> _lut{};
    QString _lutKey;
    QElapsedTimer _lutAge;

    // Real live reference defaults (Setup > Display > RX1 > Waterfall),
    // 2026-08-07 - NOT this class's own original -140/0 placeholder,
    // which was never checked against a live config until now. Mutable
    // (not constexpr) since SetColorLevels/the AGC path both need to
    // change them at runtime.
    float _lowDb = -130.0f;
    float _highDb = -80.0f;
    bool _autoLevelEnabled = false;
    float _agcOffsetDb = 0.0f;
    static constexpr float kAutoLevelSpanDb = 50.0f; // _highDb - _lowDb, held fixed while auto-leveling (matches the real live -130..-80 default span)
    static constexpr float kAutoLevelSmoothingAlpha = 0.1f; // exponential smoothing factor - low-pass filters the per-row floor estimate so the color scale doesn't jump every ~67ms frame

    static constexpr int kHistoryRows = 200;
};

} // namespace hl2::gui
