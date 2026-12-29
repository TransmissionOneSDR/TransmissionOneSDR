#pragma once

#include <QString>
#include <QWidget>

class QEvent;

#include "hl2/wdsp/ps_spectrum.hpp"

namespace hl2::gui {

/// The feedback level on a scale with its low, good and too high zones, and what the correction is doing.
class PsFeedbackMeter : public QWidget {
    Q_OBJECT
public:
    explicit PsFeedbackMeter(QWidget* parent = nullptr);

    /// `level` is WDSP's feedback value (0-256); it is only drawn while `transmitting`, since it keeps its last value afterwards.
    void SetState(bool on, bool transmitting, int level, bool applied, bool paused);

    /// Where the scale's bar starts, in widget units: it moves down with larger text.
    [[nodiscard]] int BarTop() const;

    /// On a HUD (2026-12-09, user request): no solid background, and the HUD sets the height (HudHeight() is the height the chosen look needs at this font).
    void SetHudMode(bool on) { _hud = on; update(); }
    [[nodiscard]] int HudHeight() const;
    /// Reads the saved look again (another window may have changed it); true when it changed.
    bool SyncLook();

    /// 0 the bar (classic), 1 health card, 2 gauge, 3 before and after. Right-click the meter. Remembered (puresignal/look).
    void SetLook(int look);
    [[nodiscard]] int Look() const { return _look; }
    /// What the drawn looks also show: the transmit attenuation, the calibrations so far, and each band with whether a correction is remembered.
    void SetDetails(int attenuationDb, int calibrations, const std::vector<std::pair<QString, bool>>& bands, int currentBand);
    /// The held and present distortion, for the before-and-after look (the same figures as the distortion bars).
    void SetReports(const hl2::wdsp::ToneReport& now, const hl2::wdsp::ToneReport& held, bool comparable);

protected:
    void changeEvent(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    void ApplyHeight();
    void PaintScale(QPainter& p, const QRectF& area) const;
    void PaintLook(QPainter& p) const;
    int _look = 0;
    bool _hud = false;
    int _attDb = 0;
    int _calibrations = 0;
    int _currentBand = 0;
    std::vector<std::pair<QString, bool>> _bands;
    hl2::wdsp::ToneReport _now;
    hl2::wdsp::ToneReport _held;
    bool _comparable = false;
    bool _on = false;
    bool _transmitting = false;
    bool _applied = false;
    bool _paused = false;
    int _level = 0;
};

/// Third, fifth and seventh order products below the tones, held trace against now. A shorter bar is less distortion.
class PsDistortionBars : public QWidget {
    Q_OBJECT
public:
    explicit PsDistortionBars(QWidget* parent = nullptr);

    /// The held figures are drawn only when `comparable`: a trace held with the correction off, of the same two tones.
    void SetReports(const hl2::wdsp::ToneReport& now, const hl2::wdsp::ToneReport& held, bool comparable);
    [[nodiscard]] bool ShowsHeld() const { return _comparable; }
    [[nodiscard]] QSize minimumSizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    hl2::wdsp::ToneReport _now;
    hl2::wdsp::ToneReport _held;
    bool _comparable = false;
};

} // namespace hl2::gui
