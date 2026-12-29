#pragma once

#include <algorithm>
#include <optional>
#include <utility>

#include <QImage>
#include <QStringList>
#include <QWidget>

namespace hl2::gui {

/// Custom-painted compass dial for RotatorWindow, 2026-09-28 - shows the
/// antenna's current azimuth (a solid needle) and the last commanded
/// target azimuth (a lighter marker at the rim, only drawn once one has
/// actually been sent this session), over a compass rose with N/E/S/W
/// labels and 30°-spaced tick marks. One of the two independently
/// toggleable display modes RotatorWindow offers (the other being a plain
/// numeric readout) - see RotatorWindow's own header remarks for why both
/// exist rather than picking one.
class RotatorDialWidget : public QWidget {
    Q_OBJECT

public:
    explicit RotatorDialWidget(QWidget* parent = nullptr);

    /// `known` false draws a dashed circle with no needle (matches
    /// RotatorStatus::azimuthKnown - nothing read back yet, e.g. just
    /// connected or disconnected) rather than a misleading needle at 0°.
    void SetAzimuth(bool known, int degrees);
    /// `hasTarget` false (the default, before GoToAzimuth has ever been
    /// called this session) draws no target marker at all.
    void SetTargetAzimuth(bool hasTarget, int degrees);

    /// World map inside the dial (2026-10-09): the world drawn as seen from the operator's own location, with north at the top, so a
    /// bearing on the dial points straight at the place on the map it aims the antenna at. The centre is the home locator from Settings
    /// (stats/homeLocator, else the WSPR grid); with neither set there is no map. The rings are every 5000 km.
    void SetShowMap(bool show);
    /// HUD mode: shown on a see-through HUD, so the solid backing disc and the world map (custom fills) are left out: no fill at all (the rim, ticks, letters, target marker and needle
    /// only; backingPercent is kept for callers but unused). The Rotator window keeps both.
    void SetHudMode(bool on, int backingPercent) {
        if (on == _hudMode && backingPercent == _hudBacking) return;
        _hudMode = on;
        _hudBacking = backingPercent;
        update();
    }

    /// Click to aim (the rotator HUD turns it on): a left click inside the dial emits the bearing it points at (0 = north, clockwise, whole degrees). Off by
    /// default, so the Rotator window's dial is only a display as before. While on, every click on the dial is taken here and goes no further.
    void SetClickToAim(bool on) { _clickToAim = on; }

    /// The look of the dial (2026-10-26, user: build all the compass designs so each person can choose): 0 = the original dial (world map in the Rotator window),
    /// 1 = classic ring, 2 = rotating card, 3 = arc gauge, 4 = beam wedge, 5 = segmented ring, 6 = compass rose. The new looks have no world map; on a HUD none of
    /// them has any fill.
    static constexpr int kStyleCount = 10;
    [[nodiscard]] static QStringList StyleNames();
    void SetStyle(int style) {
        style = std::clamp(style, 0, kStyleCount - 1);
        if (style == _style) return;
        _style = style;
        update();
    }
    /// The Rotator window's dial lets the user pick the look with a right click and remembers it (QSettings rotator/dialStyle); a HUD item keeps its own in its settings.
    void SetStyleFromMenu(bool on) { _styleFromMenu = on; }

    QSize sizeHint() const override { return QSize(260, 260); }

signals:
    void AzimuthClicked(int degrees);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

public:
    void ReloadHome();   // the home location was changed in Settings

private:
    void PaintNewStyle(QPainter& painter, const QPointF& center, double k);
    [[nodiscard]] QColor Accent() const;
    void RebuildMap(int diameter);

    bool _showMap = true;
    bool _clickToAim = false;
    bool _hudMode = false;
    int _style = 0;
    bool _styleFromMenu = false;
    int _hudBacking = 35;
    std::optional<std::pair<double, double>> _home;   // latitude, longitude in degrees
    QImage _mapCache;                                  // the map for _mapCacheDiameter and _mapCacheHome, premultiplied ARGB
    int _mapCacheDiameter = 0;
    std::optional<std::pair<double, double>> _mapCacheHome;
    bool _azimuthKnown = false;
    int _azimuthDeg = 0;
    bool _hasTarget = false;
    int _targetDeg = 0;
    int _beamDeg = 0;   // the antenna's beam width, shaded on the map dial; 0 = not shown (QSettings rotator/beamDeg)
};

} // namespace hl2::gui
