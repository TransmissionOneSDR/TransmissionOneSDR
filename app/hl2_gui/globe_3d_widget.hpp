#pragma once

#include <algorithm>
#include <chrono>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <QElapsedTimer>
#include <QFont>
#include <QFontMetrics>
#include <QMatrix4x4>
#include <QOpenGLBuffer>
#include <QOpenGLShaderProgram>
#include <QOpenGLTexture>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLWidget>
#include <QPoint>
#include <QTimer>
#include <QVector3D>

#include "display_refresh.hpp"
#include "hl2/dxcluster/spot_parser.hpp"
#include "hl2/logbook/qso_repository.hpp"

class QMouseEvent;
class QWheelEvent;
class QTimer;

namespace hl2::gui {

class DxClusterPanel;

// Maps Tab 3 ("Globe"), 2026-08-28 (user: "can we have the maps with
// terrain and also the 3d globe functions put into this app aswell" -
// asked for a real rotating 3D Earth, reusing the existing 3D terrain
// waterfall engine). "Reusing the engine" here means the same
// QOpenGLWidget lifecycle/shader-compile/VAO-VBO-EBO setup conventions
// AND the literal same procedural deep-space starfield shader as
// Waterfall3DWidget (waterfall_3d_widget.cpp/hpp) - that widget's own
// camera is a fixed synthwave-landscape angle with no interactivity
// (a spectrum display, not a navigable view), so this class's own orbit
// camera (drag to rotate, wheel to zoom) is new. Textures the SAME
// resources/world_terrain.png CoverageMapWidget already uses (NASA Blue
// Marble, see that class's own constructor remarks for provenance) onto
// a UV sphere, lit by one fixed directional light so shape actually
// reads as 3D rather than a flat texture on a ball. Plots the same
// worked-QSO dots + home-QTH marker as CoverageMapWidget, from the SAME
// QsoRepository/stats QSettings keys (see that class's own header
// remarks) - depth testing alone naturally hides markers on the far side
// of the globe, no manual visibility culling needed. Live DX spots +
// click-to-tune, 2026-08-28 (user: "add the function to show spots on
// the map along with the ability to click on a spot to tune") - same
// DxClusterPanel::CurrentSpots()/SpotClicked contract as
// CoverageMapWidget (see that class's own remarks), except hit-testing a
// 3D marker needs projecting through the last-used view/projection
// matrix plus a backface check (see HitTestDxSpot's own remarks) rather
// than CoverageMapWidget's plain 2D pixel-distance test.
class Globe3DWidget : public QOpenGLWidget {
    Q_OBJECT

public:
    explicit Globe3DWidget(QWidget* parent = nullptr);
    ~Globe3DWidget() override;

    /// Same ownership/refresh contract as CoverageMapWidget's own
    /// SetRepo/SetLogKey/Refresh (see that class's own remarks) - kept
    /// identical so MapsWindow can drive both tabs the same way.
    void SetRepo(hl2::logbook::QsoRepository* repo);
    void SetLogKey(const std::string& logKey);
    void Refresh();

    /// Real per-band DX-spot filtering, 2026-09-10 - same contract as
    /// CoverageMapWidget::SetTunedBand (see that method's own remarks);
    /// kept identical so MapsWindow/MainWindow can drive every map/globe
    /// widget the same way.
    void SetTunedBand(const std::string& band);

    /// Live DX spots + click-to-tune, 2026-08-28 - same contract as
    /// CoverageMapWidget's own SetDxClusterPanel (see that class's own
    /// remarks); kept identical so MapsWindow can wire both tabs the same
    /// way.
    void SetDxClusterPanel(DxClusterPanel* panel);

    /// A station this radio decoded itself (FT8, FT4, JT, WSPR), placed by its grid locator and drawn green. Static: one
    /// shared list, so every globe shows it, also one opened later. Anything that is not a locator is ignored.
    static void AddDigitalSpot(const QString& call, const QString& locator, const QString& mode);

    /// Idle auto-spin speed, 2026-08-28 (user: "give the globe rotation a
    /// slider to speed it up and slow it down") - degrees of yaw added per
    /// _autoRotateTimer tick (see that timer's own remarks); 0 pauses the
    /// spin entirely. MapsWindow owns the actual slider widget/QSettings
    /// persistence, same division of responsibility as
    /// CoverageMapWidget::SetShowGraticule.
    void SetAutoRotateSpeed(float degPerTick) { _autoRotateDegPerTick = degPerTick; }
    /// Slowest redraw cadence allowed (ms between frames); a globe on a HUD shares its window with the spectrum, so it asks for 33 (30 frames a second).
    void SetMinFrameIntervalMs(int ms) {
        _minFrameIntervalMs = ms;
        if (_autoRotateTimer) _autoRotateTimer->setInterval(FrameIntervalMsCapped());
    }
    /// No dark background and no stars: only the globe is drawn, the rest stays see-through (the HUD's globe; needs a translucent window behind it).
    void SetTransparentBackground(bool on) { _transparentBackground = on; update(); }

    QSize sizeHint() const override { return QSize(800, 600); }

signals:
    /// Same contract as CoverageMapWidget::SpotClicked - see that
    /// signal's own remarks.
    void SpotClicked(double freqKhz, const QString& mode);

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    struct WorkedPoint {
        std::string call;
        std::string entityName;
        double lat = 0.0;
        double lon = 0.0;
    };

    struct DxSpotPoint {
        std::string call;
        std::string mode;
        double freqKhz = 0.0;
        double lat = 0.0;
        double lon = 0.0;
        /// Flag emoji + callsign - same precomputed-once label as
        /// CoverageMapWidget::DxSpotPoint (see that struct's own
        /// remarks), drawn via a QPainter-on-QOpenGLWidget pass at the
        /// end of paintGL (same pattern OpenGLSpectrumRenderer's own DX
        /// spot labels already use).
        QString label;
        /// Seconds (via _pulseClock, NOT wall-clock/steady_clock - the
        /// marker vertex shader's own "currentTime" uniform needs the
        /// SAME time base) at which this spot was first seen - see
        /// RebuildDxSpots's own remarks for why this survives across
        /// rebuilds, and CompileShaders's own marker vertex shader
        /// remarks for how it drives the pulse.
        float spawnTimeSecs = 0.0f;
        /// Just the flag emoji (+ trailing space), empty if none resolved
        /// - kept separate from `label`/`call` so paintGL can draw it
        /// with the color-emoji font while drawing the plain callsign
        /// text with a normal font at the requested pen color. See
        /// paintGL's own remarks (2026-08-28) for why: "Segoe UI Emoji"
        /// is a color font, and Qt's GL text path renders color-font
        /// glyphs - including its plain ASCII ones - as fixed color
        /// bitmaps that ignore the pen entirely, not just the flag glyph.
        QString flag;
    };

    struct DigitalSpot {
        QString call;
        QString mode;
        double lat = 0.0;
        double lon = 0.0;
        float firstHeardSecs = 0.0f; // on DigitalClockSecs - drives the pulse
        float lastHeardSecs = 0.0f;  // drives the removal
    };
    static std::vector<DigitalSpot>& DigitalSpots();
    static std::vector<Globe3DWidget*>& Instances();
    static float DigitalClockSecs();
    static void PruneDigitalSpots();
    void EnsurePulseAnimRunning();

    void CompileShaders();
    void SetupSphereMesh();
    void RenderStarfield();
    /// Rebuilds the GPU marker buffer (one vertex per worked QSO dot, DX
    /// spot, and the home marker if set) from _points/_dxSpotPoints/
    /// _hasHome - called from Refresh()/RebuildDxSpots() and lazily on
    /// the first paintGL if the GL context wasn't ready yet when either
    /// last ran (matches PushRow's own "makeCurrent may fail before the
    /// widget is ever shown" caution elsewhere in this app's OpenGL
    /// widgets).
    void RebuildMarkerBuffer();
    /// Re-reads DxClusterPanel::CurrentSpots(), resolves each spot's `dx`
    /// callsign to a lat/lon (same DxccLookup::LookupLatLon
    /// CoverageMapWidget::RebuildDxSpots already uses), and rebuilds the
    /// marker buffer. Safe with _dxClusterPanel unset (just clears the
    /// spot layer).
    void RebuildDxSpots();
    /// Projects each _dxSpotPoints entry through _lastMvp (the exact
    /// matrix paintGL last drew with - same "hit-test recomputes the
    /// SAME formula used to paint" discipline as CoverageMapWidget's own
    /// HitTestDxSpot) to find which spot marker, if any, is under `pos`
    /// AND on the near-facing hemisphere (a marker's own outward
    /// direction from the globe center pointing roughly toward the
    /// camera - cheap analytic backface check, no depth-buffer readback
    /// needed since the sphere itself is the only occluder). Returns -1
    /// if none.
    [[nodiscard]] int HitTestDxSpot(const QPoint& pos) const;

    // Sphere resolution - plenty smooth for a texture-mapped globe at any
    // size this window is realistically shown at; nowhere near a real GPU
    // cost on anything this app already targets (same reasoning as
    // Waterfall3DWidget's own kGridCols/kGridRows remarks).
    static constexpr int kLatSegments = 48;
    static constexpr int kLonSegments = 96;

    QOpenGLShaderProgram* _globeProgram = nullptr;
    QOpenGLBuffer _sphereBuffer{QOpenGLBuffer::VertexBuffer};
    QOpenGLBuffer _sphereIndexBuffer{QOpenGLBuffer::IndexBuffer};
    QOpenGLVertexArrayObject _sphereVAO;
    QOpenGLTexture* _terrainTexture = nullptr;
    /// Night-side city lights + terrain-relief bump map, 2026-09-10 (user:
    /// "is there a more detailed 3d globe") - the nicer look comes from
    /// exactly these two textures plus an atmosphere glow - see
    /// CompileShaders's own globe fragment shader remarks for how they're
    /// actually used, and _atmosphereProgram below for the glow). Same
    /// resources/ + applicationDirPath() loading convention as
    /// _terrainTexture; see this class's own CMakeLists.txt POST_BUILD
    /// copy step for provenance (three-globe's own CDN example assets,
    /// fetched once and vendored, not loaded from the network at runtime).
    QOpenGLTexture* _nightTexture = nullptr;
    QOpenGLTexture* _bumpTexture = nullptr;
    int _sphereIndexCount = 0;

    /// Worked-QSO dots + live DX spots + home marker, rendered as real
    /// teardrop "map pin" mesh geometry (2026-09-10 - see this class's
    /// own header remarks for the pushpin -> teardrop pivot and
    /// BuildPinLocalMesh's own remarks for the mesh itself). One shared
    /// unit pin shape gets CPU-transformed (oriented along each marker's
    /// outward-from-globe-center direction, scaled to that marker's own
    /// kPinHeight*, translated to its surface anchor) and appended into
    /// this one combined buffer per RebuildMarkerBuffer call - same
    /// "tessellate once, bake per-instance transforms on the CPU"
    /// convention this widget already uses for its other dynamic layers.
    /// _pinVertexCount is a GL_TRIANGLES vertex count (3 per triangle),
    /// NOT a marker count - it was called _markerCount back when this
    /// drew one GL_POINTS vertex per marker.
    QOpenGLShaderProgram* _markerProgram = nullptr;
    QOpenGLBuffer _markerBuffer{QOpenGLBuffer::VertexBuffer};
    QOpenGLVertexArrayObject _markerVAO;
    int _pinVertexCount = 0;
    bool _markersDirty = false;

    /// Great-circle tracking lines to every live spot, 2026-09-09 (user:
    /// "3D pins for the spotting and also the animated lines we have on
    /// the coverage map") - 3D counterpart to CoverageMapWidget's own
    /// tracking-line feature (see that class's own remarks for the full
    /// user-facing story). Built alongside the marker buffer in
    /// RebuildMarkerBuffer (same _points/_dxSpotPoints/_hasHome inputs,
    /// same dirty-flag/rebuild-timing discipline - a separate buffer, not
    /// reusing the marker one, since these are GL_LINES not GL_POINTS
    /// and need a distance-along-path attribute the markers don't).
    /// Animated via a per-fragment scrolling dash pattern (see
    /// CompileShaders's own tracking-line shader remarks) rather than
    /// rewriting the vertex buffer every frame - same "shader-driven
    /// animation over a static buffer" approach the marker pulse already
    /// uses.
    QOpenGLShaderProgram* _trackingLineProgram = nullptr;
    QOpenGLBuffer _trackingLineBuffer{QOpenGLBuffer::VertexBuffer};
    QOpenGLVertexArrayObject _trackingLineVAO;
    int _trackingLineVertexCount = 0;

    // Same procedural deep-space starfield as Waterfall3DWidget - see
    // this class's own header remarks up top for why it's duplicated
    // rather than shared (same file-local tradeoff that widget's own
    // MeterGradientColor duplication already accepted).
    QOpenGLShaderProgram* _starfieldProgram = nullptr;
    QOpenGLBuffer _starfieldBuffer{QOpenGLBuffer::VertexBuffer};
    QOpenGLVertexArrayObject _starfieldVAO;

    // Orbit camera - yaw/pitch/distance around a fixed origin (the globe
    // never itself translates), degrees for yaw/pitch so the mouse-delta
    // sensitivity math below stays in intuitive units.
    bool _transparentBackground = false;
    float _yaw = 20.0f;
    float _pitch = 15.0f;
    float _distance = 3.0f;
    bool _dragging = false;
    QPoint _lastMousePos;
    QPoint _pressPos; // recorded on mousePressEvent - mouseReleaseEvent compares against this to tell a click from a drag-release

    /// Idle auto-spin, 2026-08-28 (user: "the globe map needs a rotation
    /// added to it") - ticks _yaw on its own whenever the user isn't
    /// actively dragging, same "self-running QTimer owned by the widget"
    /// pattern as _dxSpotRefreshTimer/_pulseAnimTimer above. Always
    /// running rather than stop/start around drags - mousePressEvent just
    /// skips advancing yaw while _dragging is true, simplest way to avoid
    /// fighting the user's own rotation.
    QTimer* _autoRotateTimer = nullptr;
    float _autoRotateDegPerTick = 0.08f; // matches kAutoRotateDegPerTick's own default, see SetAutoRotateSpeed
    int _minFrameIntervalMs = 0;
    int FrameIntervalMsCapped() const { return std::max(_minFrameIntervalMs, FrameIntervalMs(this)); }

    // Cached from paintGL's own last frame - HitTestDxSpot re-derives
    // screen-space marker positions from these rather than recomputing
    // the camera (which depends on _yaw/_pitch/_distance at PAINT time,
    // not necessarily still current by the time a click is processed -
    // e.g. mid-drag).
    QMatrix4x4 _lastMvp;
    QVector3D _lastCameraPos;

    hl2::logbook::QsoRepository* _repo = nullptr; // not owned
    std::string _logKey = "ham";
    std::string _tunedBand; // empty = no extra narrowing beyond _logKey's own ham/11m split - see SetTunedBand's own remarks
    std::vector<WorkedPoint> _points;
    std::unordered_map<std::string, std::pair<double, double>> _latLonCache;
    bool _hasHome = false;
    double _homeLat = 0.0;
    double _homeLon = 0.0;

    DxClusterPanel* _dxClusterPanel = nullptr; // not owned
    QTimer* _dxSpotRefreshTimer = nullptr;
    std::vector<DxSpotPoint> _dxSpotPoints;
    /// spawnTimeSecs per spot, keyed by "call|freqKhz" - same
    /// cross-rebuild survival as CoverageMapWidget's own
    /// _spotFirstSeenAt (see that member's own remarks).
    std::unordered_map<std::string, float> _spotFirstSeenAt;
    /// Time base every spawnTimeSecs value and the marker shader's own
    /// "currentTime" uniform are both measured against - started once in
    /// the constructor, monotonic for this widget's whole lifetime.
    QElapsedTimer _pulseClock;
    /// DX-spot label fonts, 2026-09-13 perf fix - paintGL's own label
    /// overlay used to construct these fresh (QFont + QFontMetrics, which
    /// does real font-engine lookup work) every single frame regardless of
    /// whether anything about the font ever changes. Built once here
    /// instead. NOTE: the label PLACEMENT itself (position/overlap-
    /// avoidance) is intentionally still recomputed every frame - unlike
    /// the Coverage Map's greyline mask, the camera genuinely rotates
    /// during auto-spin, so every spot's true screen position really does
    /// change frame to frame; caching that would desync labels from their
    /// own markers, not just save CPU.
    QFont _dxLabelFont{"Segoe UI Emoji", 9};
    QFontMetrics _dxLabelFontMetrics{_dxLabelFont};
    QFont _dxCallsignFont{"Courier", 9};
    /// Drives repaints while any spot is within its pulse window - same
    /// self-stopping contract as CoverageMapWidget's own _pulseAnimTimer.
    QTimer* _pulseAnimTimer = nullptr;

    bool _glReady = false;
};

} // namespace hl2::gui
