#pragma once

#include <array>
#include <functional>
#include <optional>
#include <vector>

#include <QMainWindow>
#include <QPoint>
#include <QString>
#include <QStringList>
#include <QWidget>

class QMenu;
class QGridLayout;
class QPainter;
class QPushButton;
class QTimer;

namespace hl2::gui {

struct DialSpot {
    QString call;
    QString mode;
    long long hz = 0;
    bool operator==(const DialSpot&) const = default;
};

struct DialDecode {
    long long utcSeconds = 0;
    double snrDb = 0.0;
    QString mode;
    QString call;
    QString message;
    bool operator==(const DialDecode&) const = default;
};

/// What the dial window shows. Index 0 = RX1, 1 = RX2.
struct DialRadioState {
    bool connected = false;
    bool transmitting = false;
    bool rx2On = false;
    std::array<long long, 2> frequencyHz{0, 0};
    std::array<QString, 2> mode;
    std::array<int, 2> volumePercent{0, 0};
    std::array<double, 2> signalDbm{-127.0, -127.0};
    int filterWidthHz = 0;      // RX1; 0 = not shown
    bool haveTxMeters = false;
    double txWatts = 0.0;
    double txSwr = 1.0;

    // The rest are only filled for the screen that is showing (DialHost::details).
    double txMicDb = -100.0;                 // -99 and below = none
    int squelchPercent = -1;                 // RX1 squelch level; below 0 = not known
    bool squelchOn = false;
    QString agc;                             // "off", "long", "slow", "med", "fast" or "custom"
    std::array<bool, 4> noise{};             // NR, NB1, NB2, Notch
    std::vector<DialSpot> spots;             // newest first
    std::vector<DialDecode> decodes;         // newest first
    QString pureSignal;
    struct Amplifier {
        bool connected = false, operate = false, transmitting = false;
        int band = 0, gain = 0;              // band 1-9 = 160 m..10 m; 0 = unknown
        QString supply;
        bool operator==(const Amplifier&) const = default;
    } amp;
    struct Antenna {
        bool connected = false, autoMode = false;
        QStringList labels;
        std::vector<bool> active;
        bool operator==(const Antenna&) const = default;
    } antenna;
    struct Rotator {
        bool connected = false, demo = false, azimuthKnown = false, hasTarget = false;
        int azimuthDeg = 0, targetDeg = 0;
        bool operator==(const Rotator&) const = default;
    } rotator;
    int keyerPlaying = -1;                   // the voice keyer message being sent; below 0 = none
    QString keyerName;
    int keyerCount = 0;
    long long utcMs = 0;                     // 0 = the window uses the computer's clock
    bool operator==(const DialRadioState&) const = default;
};

enum class DialView {
    Rx1 = 0, Volume = 1, Rx2 = 2, Filter, Squelch, Agc, Noise, Spots, Decodes, TxMeters, Status, Clock, PureSignal, Amplifier,
    Antenna, Rotator, Keyer, WorldClock
};
constexpr int kDialViewCount = 18;

/// The small half-filled spot at the foot of a round dial that is tapped for the next look: where it is, and drawing it.
[[nodiscard]] QRectF LookSpotIn(const QRectF& circle);
void PaintLookSpot(QPainter& painter, const QRectF& circle);

/// What has been chosen on the dial itself, for the screens that have a choice.
struct DialPick {
    int filterStepHz = 50;
    int noise = 0;                   // 0 NR, 1 NB1, 2 NB2, 3 Notch
    QString spotCall;                // empty or gone from the list = the newest
    int decode = 0;                  // 0 = newest
    int clockCycle = 0;              // 0 FT8, 1 FT4, 2 one minute
    double txPeakWatts = 0.0;        // sets the scale of the power ring
    int rotatorPicked = -1;          // a bearing chosen but not yet sent
    int worldPlace = 0;              // which of the world clock places
    bool rotatorMoving = false;
    QString rotatorNote;             // why the rotator refused
};

/// The text and ring drawn on the round screen.
struct DialFace {
    QString header;
    QString main;
    QString middle;
    QString footer;
    double ring = -1.0;         // 0..1; below 0 = no ring
    double redFrom = 1.0;       // the ring is red past this point
    bool live = false;          // the main line is a live value (drawn green)
    bool transmit = false;      // header and main line drawn red
    bool compass = false;       // a compass ring instead (the rotator screen): north at the top
    int azimuthDeg = -1;        // where the antenna points; below 0 = unknown
    int wantedDeg = -1;         // where it is to go; below 0 = none
    long long hz = -1;          // the frequency on show (RX screens); below 0 = not a frequency screen
    long long stepHz = 0;       // the tuning step, so the looks that turn with the dial know how far one click is
    QByteArray zone;            // a world clock's time zone; the Needle look then draws hands
    long long utcMs = 0;        // the moment the hands show
    std::optional<bool> day;    // a world clock: is the sun up there
    bool operator==(const DialFace&) const = default;
};

/// What the CT's own centre dial is showing, as its plugin reports it. `screen` is the plugin's name for it ("rx1", "volume", ...).
struct CtDialScreen {
    QString screen;
    DialFace face;
};

/// How the dial window reaches the radio and the CT. It tunes, sets receive volume and RX1's filter width, squelch, AGC, noise
/// tools and, on a tap, moves or stops the rotator. It has no way to transmit or to change drive, amplifier or antenna.
struct DialHost {
    std::function<DialRadioState()> state;
    std::function<void(int receiver, long long hz)> tune;
    std::function<void(int receiver, int percent)> setVolume;
    std::function<std::optional<CtDialScreen>()> ctDial;                  // empty = no T1 screen is on the CT's dial
    std::function<void(DialView view, DialRadioState& state)> details;     // fills what only that screen needs
    std::function<void(int hz)> setFilterWidth;
    std::function<void(int percent)> setSquelch;
    std::function<void(bool on)> setSquelchOn;
    std::function<void(const QString& mode)> setAgc;
    std::function<void(int which, bool on)> setNoise;
    std::function<QString(int degrees)> rotatorGo;                        // returns why not; empty = done
    std::function<void()> rotatorStop;
    std::function<void(DialView view, int receiver)> showAlone;           // the screen as a round dial of its own, over RX1 or RX2
};

/// How the round screen is drawn. Classic is the Loupedeck CT copy; the others are drawn for the on-screen dial.
enum class DialLook { Classic = 0, Tape, Segments, Needle, Bezel, Minimal };
constexpr int kDialLookCount = 6;
[[nodiscard]] const char* DialLookName(DialLook look);

/// Draws the round screen, with its rim, inside `circle` (a square). `seeThrough` leaves out the black disc (on a HUD).
/// The compass screen (the rotator) is always drawn the classic way.
void PaintDialFace(QPainter& painter, const QRectF& circle, const DialFace& face, bool seeThrough = false,
                   DialLook look = DialLook::Classic);

[[nodiscard]] DialFace BuildDialFace(const DialRadioState& state, DialView view, int volumeReceiver, long long stepHz,
                                     const DialPick& pick = {});
[[nodiscard]] QString DialSignalText(double dbm);
[[nodiscard]] double DialSignalFraction(double dbm);
/// The new frequency after the dial moves by `deltaHz`. A frequency already outside the dial's limits does not jump.
[[nodiscard]] long long DialTunedHz(long long fromHz, long long deltaHz);

/// The round screen, copying the one on the Loupedeck CT. Mouse wheel, dragging round the dial and the arrow keys turn it;
/// a click or Enter taps it.
class DialScreenWidget : public QWidget {
public:
    explicit DialScreenWidget(QWidget* parent = nullptr);
    void SetFace(const DialFace& face);
    [[nodiscard]] const DialFace& Face() const { return _face; }
    /// The look is remembered (dialWindow/look). The right button offers the choice.
    void SetLook(DialLook look);
    [[nodiscard]] DialLook Look() const { return _look; }
    void SyncLook();                            // takes up the remembered look, if it was changed elsewhere
    /// Where this dial remembers its look. A key not used before starts with the Tuning Dial window's look.
    void SetLookKey(const QString& key);
    /// The small spot at the foot of the dial: a tap on it (finger or mouse) goes to the next look.
    [[nodiscard]] QRectF LookSpot() const;

    std::function<void(int clicks)> turned;
    std::function<void()> tapped;
    bool leaveCtrlPresses = false;              // on a HUD, Ctrl + drag moves the item: the press is passed on
    std::function<void(QMenu&)> extraMenu;      // more entries for the right-button menu

    [[nodiscard]] QSize sizeHint() const override { return {360, 360}; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    [[nodiscard]] double AngleOf(const QPointF& point) const;
    void Turn(int clicks);

    DialFace _face;
    DialLook _look = DialLook::Classic;
    QString _lookKey = QStringLiteral("dialWindow/look");
    QPoint _pressedAt;
    double _lastAngle = 0.0;
    double _dragDegrees = 0.0;  // turned since the last whole click
    int _wheelRemainder = 0;
    bool _pressed = false;
    bool _dragged = false;
};

/// The name of a screen, as on its button.
[[nodiscard]] QString DialViewName(DialView view);

/// How the dials that are on their own (the round-dial HUDs) reach the radio. Set once by the main window.
void SetDialAloneHost(DialHost host);
[[nodiscard]] const DialHost& DialAloneHost();

/// View > Tuning Dial: an on-screen copy of the Loupedeck CT dial with every T1 screen the CT's dial has.
/// While a T1 screen is on the CT's dial the window shows the same one, and takes over its view, tuning step and volume
/// receiver (and the filter step, noise tool, spot, decode and clock cycle). Choosing something here that the CT cannot see
/// goes back to this window's own screen until the CT changes.
class TuningDialWindow : public QMainWindow {
public:
    /// With `alone` it is one screen's round dial and nothing else, to sit inside a HUD: it tunes and taps like the window,
    /// does not follow the Loupedeck CT, and leaves the window's remembered screen and place alone.
    explicit TuningDialWindow(DialHost host, QWidget* parent = nullptr, std::optional<DialView> alone = std::nullopt);

    void SelectView(DialView view);
    [[nodiscard]] DialView View() const { return _view; }
    void Turn(int clicks);
    void Tap();
    void Refresh();             // reads the radio and the CT, and redraws
    /// How many columns the screen buttons are laid out in; the rows follow. Remembered (dialWindow/columns).
    void SetButtonColumns(int columns);
    [[nodiscard]] int ButtonColumns() const { return _columns; }
    [[nodiscard]] int ButtonRows() const { return (kDialViewCount + _columns - 1) / _columns; }
    [[nodiscard]] bool FollowingCt() const { return _following; }
    [[nodiscard]] const DialFace& Face() const { return _screen->Face(); }

protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    [[nodiscard]] int VolumeReceiver(const DialRadioState& state);
    void FollowCt(const std::optional<CtDialScreen>& ct);
    void CheckButton();
    void PlaceButtons();
    void AddLayoutMenus(QMenu& menu);   // the right button's Rows and Columns choices
    void LeaveCt();
    [[nodiscard]] DialRadioState Read();
    [[nodiscard]] QString Key(const char* name) const;   // where this dial remembers a choice
    [[nodiscard]] int SpotIndex(const DialRadioState& state) const;

    DialHost _host;
    DialScreenWidget* _screen = nullptr;
    std::array<QPushButton*, kDialViewCount> _viewButtons{};
    QGridLayout* _buttonGrid = nullptr;
    int _columns = 4;
    QTimer* _refresh = nullptr;
    DialView _view = DialView::Rx1;
    int _step = 1;
    int _volumeReceiver = 0;
    QString _ctScreen;          // the CT's screen and what is chosen on it, as last seen; a change in either starts following
    QString _ctChoice;
    DialPick _pick;
    int _filterStep = 1;
    long long _rotatorPickedAt = 0;
    long long _rotatorAskedAt = 0;
    long long _rotatorMovedAt = 0;
    long long _rotatorNoteAt = 0;
    int _rotatorMovedFrom = -1;
    bool _wasKeyed = false;
    bool _following = false;
    bool _alone = false;
    int _aloneView = 0;
    int _lookTick = 0;
};

} // namespace hl2::gui
