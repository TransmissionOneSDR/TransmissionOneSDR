#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QPixmap>
#include <QWidget>
#include <array>
#include <optional>
#include <utility>

#include "hl2/beacon/beacon_listener.hpp"
#include "hl2/beacon/ncdxf.hpp"

class QMouseEvent;
class QPaintEvent;
class QWheelEvent;
class QShowEvent;
class QHideEvent;
class QTimer;
class QMenu;
class QPainter;

namespace hl2::gui {

/// World map for the Beacon Monitor: the 18 NCDXF beacons as dots, the beacons on the air right now ringed and pulsing, and for every beacon the
/// listener heard an animated arc from your station: a bright spot runs along the great-circle path with a fading trail. Arcs are coloured by
/// beacon frequency. A beacon listened to and not heard is grey; one not tried yet is dim. A result older than 30 minutes is shown faded and still.
class BeaconMapWidget : public QWidget {
    Q_OBJECT

public:
    explicit BeaconMapWidget(QWidget* parent = nullptr);

    void SetHome(std::optional<std::pair<double, double>> home);
    void NoteResult(const hl2::beacon::BeaconResult& result);
    /// -1 = all five frequencies, 0-4 = only that frequency's results and on-air beacon.
    void SetFrequencyFilter(int frequencyIndex);
    /// The look for a HUD: no dark fill (the map floats over the spectrum, the world picture faded) and it may be as small as a HUD item.
    void SetHudLook(bool on);
    /// 0 world map (the original), 1 reach rings (you in the middle, beacons by bearing and distance), 2 beacon board (a grid of beacons by band).
    void SetLook(int look);
    [[nodiscard]] int Look() const { return _look; }
    void AddLookMenu(QMenu& menu);

protected:
    void paintEvent(QPaintEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    struct State {
        bool listened = false;
        bool heard = false;
        double timeUnix = 0.0;
        double riseDb = 0.0;
    };

    QImage _terrain;
    QPixmap _background;   // the scaled world picture, redrawn only when the window size changes (the animation repaints 25 times a second)
    std::optional<std::pair<double, double>> _home;
    std::array<std::array<State, 5>, 18> _state{};   // [beacon][frequency]
    std::array<std::pair<double, double>, 18> _position{};   // lat, lon of each beacon (centre of its grid square)
    std::array<bool, 18> _hasPosition{};
    int _filter = -1;
    // The part of the world shown: zoom 1 = the whole map; at zoom z the view is 1 / z of the world wide and high, its top-left corner at (_viewX, _viewY) in 0..1.
    double _zoom = 1.0;
    double _viewX = 0.0;
    double _viewY = 0.0;
    double _bgZoom = 0.0, _bgViewX = 0.0, _bgViewY = 0.0;   // what _background was drawn for
    bool _panning = false;
    QPoint _panFrom;
    double _panStartX = 0.0, _panStartY = 0.0;
    void ClampView();
    bool _hudLook = false;
    int _look = 0;
    void PaintAltLook(QPainter& p);
    QTimer* _timer = nullptr;
    QElapsedTimer _clock;
};

} // namespace hl2::gui
