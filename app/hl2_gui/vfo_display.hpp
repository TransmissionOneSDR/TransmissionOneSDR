#pragma once

#include <QString>
#include <QWidget>

namespace hl2::gui {

// Big click/scroll-tunable VFO frequency display, 2026-08-13 - a real VFO
// digit readout (like a known-good reference implementation's own VFO display) added alongside
// ReceiverPanel's existing plain "RX1 Frequency" QLineEdit: hover a digit
// and scroll to step the frequency by that digit's own place value (1Hz up
// to 10MHz), or click a digit's upper/lower half to nudge by +/-1 step.
// Read-only as far as its own state goes - SetFrequencyHz is the only
// external write path, and it never talks to the radio itself. MainWindow
// owns the single source of truth (the existing _frequencyEdit text field
// and _session->SetRx1Frequency call sites); this widget just requests
// changes via FrequencyChangeRequested and gets told the result via
// SetFrequencyHz, same "display reflects state, never assumes it" pattern
// every other retune path (band select, VFO favorites, touch console) in
// this app already follows.
class VfoDisplayWidget : public QWidget {
    Q_OBJECT

public:
    explicit VfoDisplayWidget(QWidget* parent = nullptr);

    void SetFrequencyHz(double hz);
    /// The top of the range (60 MHz unless a VHF/UHF receiver is in use); more digits appear when it needs them.
    void SetMaxHz(double hz);
    [[nodiscard]] double FrequencyHz() const { return _frequencyHz; }
    /// Shows a frequency that is not this receiver's (the DAB channel), for looking at only: FrequencyHz() is unchanged and the
    /// digits cannot be tuned. 0 goes back to the receiver's own.
    void ShowElsewhereHz(double hz);

    // Mouse WHEEL step size, 2026-09-07 (real user-reported bug: "i select
    // the step but it does not apply it" - mouse-wheel tuning here used
    // the hovered DIGIT's own place value, completely independent of the
    // app's global "Tuning Step" combo - which only ever drove the
    // spectrum/waterfall widgets' own wheel stepping, see
    // MainWindow::OnTuneStepChanged's own SetBaseStepHz push to those.
    // From the user's own perspective, picking a Tuning Step and then
    // wheel-scrolling on the MOST prominent frequency readout and getting
    // a DIFFERENT step than the one just selected reads as "the step
    // isn't being applied," a completely reasonable expectation this
    // class just never met). Called from the same OnTuneStepChanged that
    // already pushes to the 4 spectrum/waterfall widgets, so wheel-
    // scrolling here now steps by the SAME globally-configured amount as
    // everywhere else - CLICKING a digit's upper/lower half is
    // deliberately UNCHANGED (still that digit's own place value - a
    // separate, precise "nudge this exact digit" gesture, not a
    // "tuning step" one, matches this widget's own real-radio-VFO
    // heritage per its class remarks above).
    void SetWheelStepHz(double hz) { _wheelStepHz = hz; }

    // Per-instance accent override, 2026-09-17 (user: "add a tab so each
    // rx has the choice of accent colours") - empty (the default) means
    // "follow the app-wide preset", exactly this widget's original
    // behavior; RX1/RX2's own instances get their own independently-chosen
    // preset name here instead, from Rx1Window/Rx2Window::BuildUi - see
    // theme.hpp's own AccentColor()/AccentLightColor() remarks for the
    // shared mechanism this passes straight through to.
    void SetAccentPresetOverride(const QString& presetName) { _accentPresetOverride = presetName; }

    /// Overlay look (user, 2026-10-15): no card or border, just the digits with a soft shadow, for placing over the spectrum.
    void SetOverlayStyle(bool on);
    /// In overlay style only the digits take mouse input; the rest of the box falls through to the spectrum behind it.
    void UpdateOverlayMask();
    /// Bounding box of the digits and the MHz suffix, in this widget's coordinates (what is actually visible in overlay style).
    [[nodiscard]] QRect VisibleTextRect() const;

    QSize sizeHint() const override;

signals:
    void FrequencyChangeRequested(double newFrequencyHz);

protected:
    void paintEvent(QPaintEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    // 8 digits: 2 MHz + 3 kHz + 3 Hz, formatted "14.074.000" - covers the
    // app's existing 0-60MHz frequency range (QDoubleValidator(0.0, 60.0)
    // on _frequencyEdit) with room to spare.
    static constexpr int kDigitCount = 8;

    void UpdateDigits();
    static double PlaceValue(int digitIndexFromRight);
    // Digit index (0 = rightmost/least significant), or -1 if x isn't over
    // any digit. Recomputes layout on the fly from current font metrics -
    // cheap enough at this widget's size, and avoids a second cached-layout
    // path that could drift from paintEvent's own layout.
    int DigitIndexAt(int x) const;
    QRect DigitRect(int digitIndexFromRight) const;
    void RequestStep(int digitIndexFromRight, int direction);

    double _frequencyHz = 14'074'000.0;
    double _maxHz = 60'000'000.0;
    double _elsewhereHz = 0.0;   // above 0: what is drawn instead of _frequencyHz
    int _digits = kDigitCount;   // 8, or more when _maxHz needs them
    int _hoverDigit = -1;
    // 1kHz - matches _tuneStepCombo's own construction-time default
    // (receiver_panel.cpp) until MainWindow's own OnTuneStepChanged pushes
    // the real current value, same convention as the spectrum/waterfall
    // widgets' own SetBaseStepHz.
    double _wheelStepHz = 1000.0;
    // Empty = follow the app-wide accent preset - see SetAccentPresetOverride's own remarks.
    QString _accentPresetOverride;
    bool _overlayStyle = false;
};

} // namespace hl2::gui

namespace hl2::gui {

/// Puts `vfo` over the top-middle of `area` (the spectrum stack) and optionally the signal `meter` at its top right, without a border,
/// and keeps them placed as it resizes. They are parented to `host` (the group around the spectrum/waterfall splitter, default `area`),
/// so they stay on top and in place when the splitter is dragged up to show more waterfall.
void PlaceVfoOnSpectrum(VfoDisplayWidget* vfo, QWidget* host, QWidget* meter = nullptr, QWidget* area = nullptr);
/// Takes it back off the spectrum (the caller then puts it in a normal layout).
void ReleaseVfoFromSpectrum(VfoDisplayWidget* vfo, QWidget* meter = nullptr);

} // namespace hl2::gui
