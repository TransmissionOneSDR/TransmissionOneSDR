#pragma once

#include <chrono>
#include <algorithm>
#include <optional>
#include <vector>

#include <QColor>
#include <QFont>
#include <QImage>
#include <QPixmap>
#include <QTimer>
#include <memory>
#include "video_background.hpp"
#include "custom_gradient.hpp"
#include <QCoreApplication>
#include <QPoint>
#include <QSettings>
#include <QRect>
#include <QString>
#include <QVariant>
#include <QWidget>

#include "spectrum_spot.hpp"
#include "spectrum_data_layer.hpp"
#include "tx_outline.hpp"
#include "tx_looks.hpp"

class QAction;
class QMenu;
class QMouseEvent;
class QPainter;
class QPinchGesture;
class QWheelEvent;
class QContextMenuEvent;

namespace hl2::gui {

/// Renders a live RX spectrum as a filled line plot - the pixel array
/// comes straight from hl2::wdsp::SpectrumAnalyzer::GetPixels (WDSP's own
/// real FFT/detector pipeline, see that class's own remarks), this widget
/// only draws it. Waterfall/zoom/pan added 2026-08-03 (see
/// WaterfallWidget/SpectrumAnalyzer::SetZoomPan); click-to-tune added
/// same day - see this class's own mouse-event remarks below.
class SpectrumWidget : public QWidget, public SpotSource {
    Q_OBJECT

public:
    explicit SpectrumWidget(QWidget* parent = nullptr);
    ~SpectrumWidget() override;
    struct WorkerState;   // worker-thread drawing state (defined in the .cpp; public only so the job function there can name it)

    /// Enable ultra-quality HiDPI rendering (native device resolution + 16-bit
    /// float precision), 2026-08-15 (user: "HiDPI2K display mode with the ultra
    /// quality rendering option"). Requires RTX 3060+ for smooth 2K/4K rendering.
    void SetUltraQuality(bool enabled) { _ultraQuality = enabled; update(); }

    /// Replaces the currently-displayed pixel frame and repaints. `pixels`
    /// are WDSP's own dB-scaled amplitude values, left-to-right across the
    /// displayed span - size may vary call to call (this widget always
    /// draws whatever's given, stretched to its own current width).
    void SetPixels(const std::vector<float>& pixels);

    /// Frequency ruler, 2026-08-06 - matches a known-good reference implementation's own spectrum display
    /// (a labeled tick axis below the trace). `minHz`/`maxHz` are the real
    /// absolute frequencies (not offsets) at this widget's left/right
    /// edges - the caller (MainWindow) already has exactly this from the
    /// tuned frequency + SpectrumAnalyzer::GetVisibleOffsetRangeHz (the
    /// same real math OnSpectrumTuneRequested's own click-to-tune already
    /// uses), so this widget still only ever draws what it's given rather
    /// than owning any frequency/zoom state itself - same "pixels/fractions
    /// in, no Hz math here" boundary as TuneRequested's own remarks.
    /// maxHz <= minHz (the default, before the first real call) disables
    /// the ruler entirely - matches SetPixels({})'s own "nothing to draw
    /// yet" convention. `tunedHz` draws the vertical tuning line - passed
    /// separately rather than assumed as (minHz+maxHz)/2 since pan can
    /// shift the visible window off-center from the tuned frequency (see
    /// SpectrumAnalyzer::SetZoomPan's own pan remarks).
    void SetFrequencyRange(double minHz, double maxHz, double tunedHz);

    /// TX filter passband shading, 2026-08-08 (real live reference
    /// `Show_TX_Filter` field, found during a full settings-surface
    /// audit - default OFF, matching the real active "SSB 3.3k CFC"
    /// profile's own live value). `lowOffsetHz`/`highOffsetHz` are
    /// relative to the tuned frequency, same sign convention as
    /// `ComputeTxFilterEdges` (MainWindow.cpp) already uses for the real
    /// WDSP TX bandpass push - this widget just draws whatever it's
    /// given, no Hz/mode logic of its own (same boundary as the ruler's
    /// own ownership split). Shown whenever `visible` is true and the
    /// ruler itself is active, regardless of actual PTT state - a
    /// preview of what WOULD be transmitted (matches real reference
    /// behavior: this is a display preference, not a PTT-gated overlay).
    void SetTxFilterEdges(double lowOffsetHz, double highOffsetHz, bool visible);
    /// TX spectrum: the selectable TX widths as markers across the top. edgeOffsetHz = where each width's far edge falls
    /// relative to the carrier (positive for USB, negative for LSB); the current one is highlighted. Empty = none (non-SSB mode).
    struct TxWidthMarker {
        double edgeOffsetHz = 0.0;
        double nearOffsetHz = 0.0;   // the passband's other edge (the one next to the carrier)
        QString label;
    };
    void SetTxWidthMarkers(std::vector<TxWidthMarker> markers, int currentIndex);
    /// Lets the user drag the shaded TX bandwidth's edges (the TX spectrum, 2026-10-16). Only the edges ticked here can be
    /// grabbed; the owner decides which edges mean something for the current TX mode and acts on TxFilterEdgeDragged.
    void SetTxFilterEdgeDrag(bool lowEdge, bool highEdge);

    /// RX passband shading, 2026-08-16 (user: "have a look at the
    /// bandwidth indicator on the spectrum is it lining up with the
    /// frequency correctly") - this widget previously had NO indicator of
    /// the ACTUAL demodulated passband at all; SetTxFilterEdges above is a
    /// TX-only preview (real reference "Show TX Filter" behavior, gated by
    /// its own checkbox, off by default) - the shaded band a user sees
    /// while just listening was always the TX mode/width combo's own
    /// passband, not what's actually being heard, genuinely misleading
    /// whenever RX and TX mode/width differ (a common, ordinary case, not
    /// just split operation). This is the real RX equivalent: always
    /// visible whenever the ruler itself is active (no opt-in checkbox -
    /// matches a known-good reference implementation's own default-on RX passband display), same
    /// low/high-offset-from-tuned-frequency convention as the TX one
    /// (`ComputeRxFilterEdges`, radio_constants.cpp, real WDSP RXA.c sign
    /// convention). Drawn in a distinct color (teal, matching this app's
    /// existing worked-signal accent) from TX's own orange so both remain
    /// visually distinguishable if TX preview is also toggled on.
    void SetRxFilterEdges(double lowOffsetHz, double highOffsetHz, bool visible);

    /// Tuning step, 2026-08-15 (user: "add a step option for tuning") -
    /// the "normal" (no modifier) mouse-wheel step size, previously
    /// hardcoded to 1kHz with no way to change it. Shift (fine) and Ctrl
    /// (coarse) stay as relative /10 and x10 multipliers of THIS value
    /// (see wheelEvent's own remarks) rather than their own separate
    /// hardcoded 100Hz/10kHz, so picking e.g. 100Hz as the base still
    /// gives a sensible fine/coarse spread (10Hz/1kHz) instead of Shift
    /// suddenly being coarser than the new normal step.
    void SetBaseStepHz(double hz) { _baseStepHz = hz; }

signals:
    /// A TX bandwidth edge is being dragged: `offsetHz` is where the pointer is, relative to the tuned (centre) frequency;
    /// `highEdge` says which edge was grabbed. Fired continuously while dragging.
    /// `finished` is true once on release, with the final offset.
    void TxFilterEdgeDragged(double offsetHz, bool highEdge, bool finished);
    /// A TX width marker in the strip across the top was clicked (index into the list given to SetTxWidthMarkers).
    void TxWidthMarkerClicked(int index);

    /// Fired on a genuine click (press+release with no meaningful drag in
    /// between) at horizontal position `fractionX` (0.0 = left edge, 1.0 =
    /// right edge of this widget, clamped) - the receiver (MainWindow)
    /// turns this into a real frequency via
    /// SpectrumAnalyzer::GetVisibleOffsetRangeHz, since this widget itself
    /// has no concept of Hz, only pixels.
    void TuneRequested(double fractionX);

    /// DX spot click-to-tune, 2026-08-27 (user: "do the logbook click-to-
    /// tune spectrum spots too") - fired INSTEAD of TuneRequested when a
    /// genuine click lands on one of the currently-drawn spot markers
    /// (see SetDxSpots's own remarks) rather than empty spectrum.
    /// `freqHz` is that spot's own real, exact frequency (not derived
    /// from the click's pixel position at all) - MainWindow looks the
    /// matching hl2::dxcluster::Spot back up by this value to also set
    /// its mode, the same TouchTuneToFrequencyMhz/TouchSetRxMode pair
    /// DxClusterPanel::TuneTo already uses for a Logbook-table
    /// double-click, so a spectrum click and a table double-click land
    /// on the exact same result.
    void SpotTuneRequested(double freqHz);
    /// The left button is being dragged up or down: slide the level scale. `dyPixels` is measured from the press (down is positive); `begin` marks the first call of a drag.
    void ScaleDragged(int dyPixels, bool begin);

    /// Fired while a real two-finger pinch/pan gesture is in progress
    /// (Windows' own touch stack, e.g. a Surface Pro or any touchscreen
    /// monitor - Qt's QPinchGesture works with both, no per-device code
    /// needed). `zoomDelta` is the incremental scale change since the
    /// last update (fingers spreading = positive, pinching together =
    /// negative) - NOT an absolute zoom level, since this widget itself
    /// has no zoom/pan state of its own (that lives in
    /// SpectrumAnalyzer::SetZoomPan, owned by MainWindow's own sliders -
    /// same "this widget only knows pixels" reasoning as TuneRequested
    /// above). `panDeltaFraction` is the two-finger center point's
    /// horizontal movement since the last update, as a fraction of this
    /// widget's own width.
    void PinchZoomPanRequested(double zoomDelta, double panDeltaFraction);

    /// Fired on a real mouse wheel scroll over this widget - matches
    /// a known-good reference implementation's own Console_MouseWheel/SnapTune exactly (2026-08-28, user:
    /// "look into thetis and see how exactly the controls are working
    /// with the frequencies"): `numSteps` is the signed notch count
    /// (usually +-1; a known-good reference implementation's own default direction - scroll up tunes
    /// up - no Ctrl-coarse modifier, the reference implementation has none), `stepHz` is the
    /// tuning step already resolved for this scroll (the base step, or
    /// base/10 with Shift held for fine tuning). MainWindow applies
    /// a known-good reference implementation's own SnapTune algorithm (always lands on a clean multiple
    /// of stepHz, not just an additive offset) rather than this widget
    /// doing the math itself, since that's radio-state snapping, not a UI
    /// interaction detail - same "widget resolves the interaction, caller
    /// resolves the radio state" split TuneRequested already uses.
    void FrequencyStepRequested(int numSteps, double stepHz);

    /// Show Noise Floor manual drag, 2026-08-21 (user: "can the noise
    /// floor level also be manually adjusted by dragging it up and down
    /// on the spectrum") - fired repeatedly while the user drags the
    /// noise floor reference line (see SetNoiseFloorEnabled's own
    /// remarks), `dbValue` already clamped to [_minDb, _maxDb]. This
    /// widget updates its OWN display immediately (no need to wait for
    /// the caller); the signal exists so MainWindow can (a) mark the
    /// auto-percentile computation as manually overridden and (b) mirror
    /// the same value onto whichever OTHER renderer (GPU/CPU) isn't the
    /// one being dragged, so both stay in sync.
    void NoiseFloorDragged(double dbValue);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void leaveEvent(QEvent* event) override;
    bool event(QEvent* event) override; // intercepts QEvent::Gesture - see HandlePinchGesture's own remarks

public:
    // dB display range, 2026-08-21 - was a hardcoded -140/0 "reasonable
    // starting guess" (2026-08-03, never verified against a real signal).
    // Corrected against the user's own live reference Display panel values
    // (read directly from the live settings DB, not a screenshot) - RX1
    // Grid Max/Min is -25/-125, RX2 is -40/-140, TX Grid is +20/-80, all
    // genuinely DIFFERENT per surface - now a per-instance setter instead
    // of one shared constant so each of this app's 3 real SpectrumWidget
    // instances (RX1, RX2, TX Meters) can be constructed with its own
    // correct real range instead of all sharing the same wrong guess.
    void SetDbRange(float minDb, float maxDb) {
        _minDb = minDb;
        _maxDb = maxDb;
        update();
    }
    [[nodiscard]] float MinDb() const { return _minDb; }
    [[nodiscard]] float MaxDb() const { return _maxDb; }

    /// Active Peak Hold, 2026-08-21 (real reference Waterfall field "Active
    /// Peak Hold" + Time(100ms)/Drop(6.0 dBm/s)) - an additional overlay
    /// trace tracking each pixel's own recent PEAK level, useful for
    /// catching brief/intermittent signals the live trace alone would
    /// let a human eye miss between frames. Real algorithm here: on a new
    /// peak, jump immediately and hold flat for `hangTimeSeconds` (a
    /// hang/plateau, not an attack time constant), then decay at
    /// `dropRateDbPerSec` until overtaken by a new peak or by the live
    /// trace itself (never drawn below the live trace - a "peak" can't be
    /// lower than what's currently there). This specific hang-then-decay
    /// shape is this app's own reasonable, standard design for this kind
    /// of overlay - NOT independently verified against a known-good reference implementation's own exact
    /// algorithm, whose real implementation lives in a compiled
    /// SpecHPSDR/PanDisplay bridge this project couldn't locate readable
    /// source for (see SpectrumAnalyzer::SetAverageMode's own remarks for
    /// the identical limitation). Off by default - an opt-in diagnostic
    /// overlay, not a change to the main trace.
    void SetPeakHoldEnabled(bool enabled);
    void SetPeakHoldParams(double hangTimeSeconds, double dropRateDbPerSec) {
        _peakHoldHangTimeSeconds = hangTimeSeconds;
        _peakHoldDropRateDbPerSec = dropRateDbPerSec;
    }

    /// Show Noise Floor, 2026-08-21 (real reference Panadapter field) - a thin
    /// reference line at the caller's own computed noise-floor level (a
    /// low-percentile of this SAME widget's own pixel data - see
    /// MainWindow's own remarks on why it has to come from the displayed
    /// spectrum itself, not an unrelated meter). Purely a display
    /// reference, distinct from Peak Hold (an overlay trace) - drawn
    /// behind the live trace like a grid line, not on top of it. Off by
    /// default, same opt-in posture as Peak Hold. Also draggable with the
    /// mouse - see NoiseFloorDragged's own remarks.
    void SetNoiseFloorEnabled(bool enabled) {
        _noiseFloorEnabled = enabled;
        update();
    }
    void SetNoiseFloorLevel(double dbValue) {
        _noiseFloorDb = dbValue;
        if (_noiseFloorEnabled) update();
    }

    /// Display Grid, 2026-08-21 (real reference field, TX's own "Display
    /// Grid" checkbox in Display > TX - Fill Panadapter is a known-good reference implementation's own
    /// "checked, greyed" i.e. not actually user-toggleable there, so not
    /// ported). RX1/RX2 keep sharing the existing app-wide "Show Spectrum
    /// Grid" GUI Settings toggle (qApp property "SpectrumGridEnabled",
    /// unchanged) - this is a genuinely separate PER-INSTANCE override on
    /// top of it, unset by default (nullopt = follow the shared toggle
    /// like before), so only a caller that explicitly wants its own
    /// independent grid control (the TX Meters window) needs to touch it.
    /// Marks this instance as RX2's spectrum, so it reads RX2's own bandwidth-bar color/opacity settings.
    void SetIsRx2(bool rx2) { _isRx2 = rx2; update(); }
    /// Marks this instance as the TX spectrum (TX Meters window): it has its own background gradient and picture
    /// (Settings > Display), the gradient following RX1's until the TX one is chosen.
    /// The TX spectrum keeps its frequency ruler along the bottom and shows the audio bandwidth in Hz along the top.
    void SetIsTx(bool tx) {
        _isTx = tx;
        if (tx) InitTxView();
        update();
    }
    /// TX spectrum: whether the radio is transmitting, and whether that is TUNE (whose carrier is left out of the voice outline).
    void SetTxState(bool transmitting, bool tuning);
    /// TX spectrum: its right-click choices (voice outline, compare, readout, width display), put into `menu` in front of `before`.
    void InsertTxMenu(QMenu& menu, QAction* before);
    /// Set while a HUD or custom meter group holds the TX spectrum: the right-click is then left to that window, which puts these
    /// choices into its own menu.
    void SetTxMenuFromHost(bool on) { _txMenuFromHost = on; }
    /// How the selectable TX widths are drawn: 0 preset pills, 1 nested bands (default), 2 slider track. Saved; right-click menu on the TX spectrum.
    void SetTxWidthStyle(int style);
    /// The TX spectrum's look (right-click to choose), kept under txSpectrum/look.
    void SetTxLook(TxLook look);
    [[nodiscard]] TxLook Look() const { return _txLook; }
    void SetTxReadings(const TxReadings& readings);
    /// HUD mode: this spectrum is shown on a see-through HUD, so the custom fill modes (background gradient, picture or video, and the gradient filled under the trace)
    /// are left out: a plain translucent backing (backingPercent) and the trace line only. The normal windows keep every fill.
    void SetHudMode(bool on, int backingPercent) {
        if (on == _hudMode && backingPercent == _hudBacking) return;
        _hudMode = on;
        _hudBacking = backingPercent;
        update();
    }
    void SetGridEnabledOverride(bool enabled) {
        _gridEnabledOverride = enabled;
        update();
    }

    /// DX Cluster spot overlay, 2026-08-27 - see SpectrumSpot's own
    /// remarks above. Replaces the whole displayed set each call (matches
    /// SetPixels's own "always draws whatever's given" convention) -
    /// MainWindow re-pushes this every time the DX Cluster panel's own
    /// spot list changes (a new spot arrives, one ages out), not once at
    /// startup.
    void SetDxSpots(const std::vector<SpectrumSpot>& spots) {
        _dxSpots = spots;
        update();
    }

    /// Digital-mode (FT8/FT4/WSPR) decode markers, 2026-10-02 - same
    /// "replace the whole displayed set each call" convention as
    /// SetDxSpots. MainWindow pushes this every time a decode arrives,
    /// capped to a small rolling count of the most recent decodes (see
    /// MainWindow::PlotSpectrumDecodeMarker's own remarks) - this widget
    /// has no time/fade concept of its own (same boundary as every other
    /// overlay here), so unlike the globe widget's own age-based pruning,
    /// aging out is purely "no longer in the list MainWindow last pushed."
    void SetDigitalSpots(const std::vector<SpectrumSpot>& spots) {
        _digitalSpots = spots;
        update();
    }

private:
    /// RX2 own colour tabs, 2026-09-22: reads `rx2Key` first when this instance is RX2, falling back to the shared
    /// RX1 property `rx1Key` when the RX2 one is unset - same "follows RX1 until set" convention
    /// NotchOverlay::paintEvent's own prop() lambda already established for the notch/passband colours. Used by
    /// every spectrum/waterfall/background/trace gradient read in this file.
    [[nodiscard]] QVariant Rx2AwareProperty(const char* rx1Key, const char* rx2Key) const {
        QVariant v;
        if (_isRx2) v = qApp->property(rx2Key);
        if (!v.isValid() || (v.typeId() == QMetaType::QString && v.toString().isEmpty())) v = qApp->property(rx1Key);
        return v;
    }

    void HandlePinchGesture(QPinchGesture* gesture);
    // DX spot click-to-tune hit-test - see SpotTuneRequested's own
    // remarks. Recomputes each spot's drawn tick/label position with the
    // EXACT same formula paintEvent's own DX-spot overlay block uses, so
    // whatever's visually clickable is always what's actually clicked -
    // returns the hit spot's freqHz, or nullopt if none.
    [[nodiscard]] std::optional<double> HitTestDxSpot(const QPoint& pos) const;

    /// DX spot label (spectrum overlay) font/color, user-selectable,
    /// 2026-09-05 (user: "add user selectable colour and fonts for the
    /// spots titles to the settings/gui section" - clarified to mean the
    /// spot labels on the SPECTRUM display, not the coverage map's own
    /// separate, already-shipped picker). Falls back to the original
    /// hardcoded values (painter's base font family/8pt, cyan
    /// QColor(0,220,255)) when unset. Read at both the paint site and
    /// HitTestDxSpot, since the font affects the label layout metrics
    /// (ComputeDxSpotLabelLayout's own fm parameter) that hit-testing
    /// must match exactly.
    [[nodiscard]] QFont GetSpotFont() const;
    [[nodiscard]] QColor GetSpotTextColor() const;

    // Shared by the DX-spot and digital-spot overlays (2026-10-02 - was
    // DX-spot-only inline code in paintEvent, extracted so the new
    // digital-mode markers draw with the exact same tick/label layout and
    // trace-following tick-bottom logic, just a different color/list).
    void PaintSpotOverlay(QPainter& painter, const std::vector<SpectrumSpot>& spots, const QColor& color,
                          int traceHeight);
    void UpdatePeakHold(const std::vector<float>& pixels);
    void PaintNoiseFloorLine(QPainter& painter, int traceHeight);
    int TraceHeightPixels() const;               // shared by paintEvent and the noise-floor drag hit-test
    int RulerTopOffset() const;                  // height of the strip above the trace: the TX spectrum's own, else 0 (the receive ruler is below the trace)
    /// Just below the lowest DX or decode label showing (SpotsBottomPx); 0 when none.
    [[nodiscard]] int SpotLabelsBottomPx() const;
    void PaintTxTopStrip(QPainter& painter);
    void InitTxView();                                      // reads the saved TX choices and comparison
    void PaintTxCompare(QPainter& painter, int traceHeight);
    [[nodiscard]] int TxPassbandSide() const;
    void SetTxViewOptions(const TxViewOptions& options);
    TxViewOptions _txOptions;
    TxVoiceOutline _txOutline;
    TxTrace _txSaved;
    TxState _txState = TxState::Idle;
    std::optional<QPoint> _txPointer;                       // widget coordinates, while the mouse is over the TX spectrum
    bool _txMenuFromHost = false;
    // TX spectrum mouse-wheel zoom: shows only the part [_viewLoFrac, _viewHiFrac] of the range given to SetFrequencyRange
    // (the trace, ruler and bandwidth bar all follow); 1x = the whole range.
    void ApplyTxZoom();
    float PixelDbForColumn(const std::vector<float>& values, int x, int w) const;   // level shown in a pixel column (floor where the data has none)
    QRect TxPillRect(size_t index) const;           // pill style: where a width's pill sits in the top strip (null if it does not fit)
    int _txWidthStyle = 1;
    TxLook _txLook = TxLook::Instrument;
    TxReadings _txReadings;
    TxWaterfall _txWaterfall;
    [[nodiscard]] double TxScale() const;           // text, strips and meters grow and shrink with the spectrum's size
    [[nodiscard]] int TxScaled(int px) const;
    [[nodiscard]] int TxReadingsHeight() const;     // the readings line above the width strip (instrument look)
    [[nodiscard]] int TxWaterfallHeight() const;    // 0 for the looks without one, or when there is no room
    [[nodiscard]] int TxStripStyle() const;         // the analyser and clean looks show the widths as pills only
    int TxWidthMarkerAt(const QPoint& pos) const;   // marker under a point in the top strip, or -1
    std::vector<TxWidthMarker> _txWidthMarkers;
    int _txWidthCurrent = -1;
    double _fullMinHz = 0.0;
    double _fullMaxHz = 0.0;
    double _viewLoFrac = 0.0;
    double _viewHiFrac = 1.0;
    bool _txUserZoomed = false;   // until the wheel is used, the TX view fits the passband and the selectable widths
    int NoiseFloorLineY(int traceHeight) const;   // same y math PaintNoiseFloorLine uses, exposed for hit-testing

    std::vector<float> _pixels;
    SpectrumDataLayerScratch _dataScratch;   // buffers the data layer is drawn with on the GUI thread (see paintEvent)

    // Worker-thread drawing of the data layer (fill, trace line, peak hold), 2026-11-06: SetPixels hands each frame to a thread-pool job that
    // draws it into a transparent image; paintEvent only blits the newest finished image (falling back to drawing it itself when none matches).
    // Off with the Settings box or the environment variable HL2_NO_WORKER_RENDER=1. The shared state outlives the widget while a job runs.
    std::shared_ptr<WorkerState> _worker;
    [[nodiscard]] bool WorkerRenderActive() const;
    bool BuildDataLayerParams(SpectrumDataLayerParams& out, bool withData) const;   // false when there is nothing to draw
    void SubmitWorkerFrame();
    bool BlitWorkerLayer(QPainter& painter, size_t styleKey);   // draws the newest finished image when it matches; false = draw it yourself

    // Active Peak Hold state - see SetPeakHoldEnabled's own remarks.
    bool _peakHoldEnabled = false;
    double _peakHoldHangTimeSeconds = 0.100; // real reference default
    double _peakHoldDropRateDbPerSec = 6.0;  // real reference default
    std::vector<float> _peakHoldValues;
    std::vector<double> _peakHoldHangRemaining; // seconds left in hang phase, per _pixels index
    std::chrono::steady_clock::time_point _peakHoldLastUpdate;
    bool _peakHoldTimerValid = false; // first UpdatePeakHold call has no valid "previous" timestamp to diff against

    // Show Noise Floor state - see SetNoiseFloorEnabled's own remarks.
    bool _noiseFloorEnabled = false;
    double _noiseFloorDb = -125.0; // matches this class's own RX1 default _minDb until the caller pushes a real value

    // Display Grid override - see SetGridEnabledOverride's own remarks.
    std::optional<bool> _gridEnabledOverride;

    // Noise floor drag state - see NoiseFloorDragged's own remarks. A
    // press within kNoiseFloorHitTolerancePixels of the line's current y
    // wins over click-to-tune (mousePressEvent checks this BEFORE the
    // existing _mouseDown/_dragMoved tune-click bookkeeping).
    static constexpr int kNoiseFloorHitTolerancePixels = 6;
    bool _draggingNoiseFloor = false;

    // See SetDbRange's own remarks above for the real per-surface values -
    // this default (RX1's own real live value) only matters for an
    // instance nobody calls SetDbRange on.
    float _minDb = -125.0f;
    float _maxDb = -25.0f;

    // Frequency ruler state/geometry - see SetFrequencyRange's own remarks.
    // kRulerHeight grown 18 -> 23, 2026-09-28 (user: "add band markers to
    // the rulers i need coloured bars to show ssb, data etc") - the extra
    // kBandSegmentBarHeight px is a real reserved sub-strip at the bottom
    // of the ruler for the new band-plan colour bar (PaintBandSegments),
    // not a cosmetic change - every other geometry constant in this file
    // (TraceHeightPixels, paintEvent's own translate, the mouse-hit
    // topOffset math) is already keyed off this one constant, so growing
    // it self-propagates correctly everywhere rather than needing its own
    // separate offset threaded through.
    static constexpr int kTxTopStripHeight = 30; // TX spectrum only: audio bandwidth bracket + audio Hz scale across the top
    static constexpr int kTxBottomRowHeight = 24; // TX spectrum only: the main Hz text, below the trace and the HUD outline
    static constexpr int kRulerHeight = 31; // reserved strip at the bottom, ticks + labels + band-segment bar
    // Grown 5 -> 13, 2026-09-28 (user: "i see the different colours just
    // no labels") - tall enough to fit a small bold mode-name label (CW/
    // DATA/SSB/FM) drawn ON the bar itself, not just a thin colour sliver.
    static constexpr int kBandSegmentBarHeight = 13; // bottom slice of kRulerHeight - see PaintBandSegments
    static constexpr int kRulerTargetTickCount = 6;
    double _rulerMinHz = 0.0;
    double _rulerMaxHz = 0.0;
    double _tunedHz = 0.0;

    // TX filter shading state - see SetTxFilterEdges's own remarks.
    double _txFilterLowOffsetHz = 0.0;
    double _txFilterHighOffsetHz = 0.0;
    bool _txFilterVisible = false;
    // Which TX bandwidth edges can be dragged (SetTxFilterEdgeDrag) and which one is being dragged right now (0 none, -1 low, 1 high).
    bool _txEdgeDragLow = false;
    bool _txEdgeDragHigh = false;
    int _draggingTxEdge = 0;
    double _lastTxDragOffsetHz = 0.0;
    /// -1 / 1 when `x` (widget pixels) is on a grabbable TX bandwidth edge, else 0.
    [[nodiscard]] int TxEdgeAt(int x) const;

    // RX passband shading state - see SetRxFilterEdges's own remarks.
    double _rxFilterLowOffsetHz = 0.0;
    double _rxFilterHighOffsetHz = 0.0;
    bool _rxFilterVisible = false;

    // Tuning step - see SetBaseStepHz's own remarks.
    double _baseStepHz = 1000.0;

    // DX Cluster spot overlay - see SetDxSpots's own remarks.
    std::vector<SpectrumSpot> _dxSpots;
    // Digital-mode decode markers - see SetDigitalSpots's own remarks.
    std::vector<SpectrumSpot> _digitalSpots;
    SpotFollower _spotFollower;   // where the names are when they follow the signal

    [[nodiscard]] static double ChooseNiceTickStepHz(double visibleSpanHz, int targetTickCount);
    [[nodiscard]] static QString FormatRulerLabel(double frequencyHz, double stepHz);
    void PaintFrequencyRuler(QPainter& painter, int traceHeight);
    // Band-plan colour bar - see kBandPlanSegments's own remarks
    // (radio_constants.hpp) and this method's own definition.
    void PaintBandSegments(QPainter& painter);

    // Background grid, 2026-08-14 - horizontal dB reference lines + vertical
    // lines at the same frequency ticks the ruler itself uses (shares
    // ChooseNiceTickStepHz so the two always agree), matching a known-good reference implementation's own
    // real spectrum look. Painted BEFORE the trace/fill so the grid sits
    // behind them, not on top.
    void PaintDbGrid(QPainter& painter, int traceHeight);
    void PaintFrequencyGridLines(QPainter& painter, int traceHeight);
    void PaintBackground(QPainter& painter);
    [[nodiscard]] QColor GetTraceColor() const;
    // Bandwidth-bar color pickers, 2026-09-05 (user: "the band width bar
    // can we add a colour picker for that", clarified to separate RX/TX
    // pickers) - RX/TX passband shading previously had a hardcoded color
    // each (teal/orange), only opacity was ever configurable (see
    // RxFilterBarColor/TxFilterBarColor's own settings_window.cpp
    // read/write site). Falls back to the original hardcoded color when
    // unset, so existing installs look unchanged until the user picks one.
    [[nodiscard]] QColor GetRxFilterBarColor() const;
    bool _isRx2 = false;
    bool _isTx = false;
    bool _hudMode = false;
    int _hudBacking = 35;
    /// Background gradient property: the TX spectrum reads its own "...Tx" key (falling back to RX1's), RX2 its "...Rx2" one.
    [[nodiscard]] QVariant BgProperty(const char* rx1Key, const char* rx2Key, const char* txKey) const {
        if (_isTx) {
            const QVariant v = qApp->property(txKey);
            if (v.isValid() && !(v.typeId() == QMetaType::QString && v.toString().isEmpty())) return v;
            return qApp->property(rx1Key);
        }
        return Rx2AwareProperty(rx1Key, rx2Key);
    }
    QPixmap _bgGradientTile;                   // one narrow column of the dithered background gradient, repeated across the widget
    QSize _bgGradientTileSize;
    std::vector<GradientStop> _bgGradientStops;
    mutable QImage _bgImageCache;       // the spectrum background picture, loaded once per file (see PaintBackground)
    mutable QString _bgImageCachePath;
    mutable QString _bgSettingPath;        // the path the next two were worked out for
    mutable bool _bgSettingIsVideo = false;
    mutable QPixmap _bgScaled;             // the still picture, already cropped and scaled to the display (see PaintBackground)
    mutable QSize _bgScaledTarget;
    mutable QString _bgScaledPath;
    mutable std::shared_ptr<VideoBackground> _bgVideo;   // live wallpaper decoder when the chosen file is a video // this instance draws RX2: use RX2's own passband color/opacity settings
    QTimer* _bgVideoTimer = nullptr;   // repaints about 30 times a second while a video is shown
    [[nodiscard]] QColor GetTxFilterBarColor() const;
    [[nodiscard]] int GetTraceOpacity() const;

    // Click-vs-drag disambiguation, 2026-08-03: a press starts a
    // POTENTIAL click; if the pointer moves more than
    // kDragThresholdPixels (in either axis) before release, it's treated
    // as a drag instead and TuneRequested does NOT fire on release. This
    // widget has nothing for a drag to actually DO yet (no pan-by-drag) -
    // the threshold still
    // matters so an accidental few-pixel jitter during a real click
    // doesn't silently cancel the tune.
    static constexpr int kDragThresholdPixels = 3;
    bool _mouseDown = false;
    bool _dragMoved = false;
    bool _scaleDragging = false;   // the press became a drag of the level scale
    QPoint _mouseDownPos;

    // Ultra-quality rendering, 2026-08-15 - HiDPI-aware native resolution
    // rendering + 16-bit float precision for smoother gradients/waterfall.
    bool _ultraQuality = true; // Default on for RTX 3060+
};

} // namespace hl2::gui
