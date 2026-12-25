#pragma once

#include <array>
#include <functional>
#include <vector>

#include <QImage>
#include <QPoint>
#include <QString>
#include <QStringList>
#include <QUrl>

#include "effect_meters.hpp"
#include "interface_panel.hpp"

// A reading the Custom Meters window can show (2026-10-20): the app already keeps one MeterWidget per measurement (TX meters, RX meters,
// S-meters, amplifier...), so a custom meter simply follows one of those. `widget` is looked up on every use because some of the windows
// that own the meters are only built when first opened; it returns null while the source does not exist.
class QMenu;

namespace hl2::gui {

class MeterWidget;
class EqStyleWidget;
class DxClusterPanel;
class BeaconWindow;
class CtLayoutWidget;

/// What the band and mode buttons of a HUD need from the program (rx is 1 or 2). Filled in by MainWindow.
struct HudChoiceHooks {
    std::function<QStringList(int rx)> bandNames;
    std::function<int(int rx)> bandCurrent;          // index into bandNames, -1 when between bands
    std::function<void(int rx, int index)> bandSelect;
    // Shortwave broadcast bands: shown as one "SW" button with a menu (like the receiver panel). Menu entry j is band index bandNames().size() + j
    // for bandCurrent / bandSelect.
    std::function<QStringList(int rx)> shortwaveNames;
    // VHF/UHF bands: a "V/UHF" button with a menu, after "SW". Menu entry k is band index bandNames().size() + shortwaveNames().size() + k.
    std::function<QStringList(int rx)> vhfNames;
    std::function<QStringList(int rx)> modeNames;
    std::function<int(int rx)> modeCurrent;
    std::function<void(int rx, int index)> modeSelect;
    // On/off buttons (kind 9): the receiver's own NR / NB / Notch... check boxes, so a click does everything the box does.
    // The buttons are named by id (table_data.hpp Toggles()), so a click can never reach a different box when the row changes.
    std::function<bool(int rx, const QString& id)> toggleState;
    std::function<void(int rx, const QString& id, bool on)> toggleSet;
};

/// The TX spectrum item of a HUD (kind 10): takes the real TX spectrum (with its Display Grid and width text) into the HUD and gives it back.
struct HudSpectrumHooks {
    std::function<QWidget*(QWidget* parent)> acquire;   // null when another HUD has it
    std::function<void()> release;
};

/// What the rotator item of a HUD (kind 11) shows right now (the same readings as the Rotator window).
struct HudRotatorState {
    bool connected = false;
    bool demo = false;
    bool azimuthKnown = false;
    int azimuthDeg = 0;
    bool hasTarget = false;   // a Go has been sent: the target marker is drawn
    int targetDeg = 0;
};
/// What the rotator item does: the same commands as the Rotator window's Go, CCW / CW (held) and STOP buttons.
struct HudRotatorHooks {
    std::function<HudRotatorState()> state;
    std::function<void(int degrees)> goTo;
    std::function<void(bool clockwise, bool on)> rotate;   // on = start turning (button pressed), off = stop (button released)
    std::function<void()> stop;
};

/// What the antenna switch item of a HUD (kind 12) shows right now (the same readings as the Antenna Switch window).
struct HudAntennaState {
    bool connected = false;
    bool autoMode = false;
    bool locked = false;           // transmitting: the ports and Auto may not be changed
    QStringList labels;            // one per port: name, band and (on the active port) the live frequency
    std::vector<bool> active;      // one per port
    QString wifi;                  // "WiFi: ssid (-60 dBm)" or "WiFi: not reported"
};
/// What the antenna switch item does: the same commands as the Antenna Switch window (select a port, Auto, rename a port).
struct HudAntennaHooks {
    std::function<HudAntennaState()> state;
    std::function<void(int port)> select;
    std::function<void(bool on)> setAuto;
    std::function<void(int port)> rename;   // asks for a new display name (right-click on a port), as the window does
    std::function<void()> openWindow;   // the Antenna Switch window itself (from the HUD's right-click menu)
};

/// The live map item of a HUD (kind 15): the DX cluster panel whose spots the map plots (null until the logbook window has made it, so the item asks again
/// on every refresh) and the tuning of a click on a spot (the same tuning as the Maps window's, never while transmitting).
struct HudMapHooks {
    std::function<DxClusterPanel*()> panel;
    std::function<void(double freqKhz, const QString& mode)> tune;
};

/// What the amplifier item of a HUD (kind 13) shows right now (the same readings as the Amplifier window).
struct HudAmplifierState {
    bool connected = false;
    bool operate = false;
    bool tx = false;
    int band = 0;                  // 1-9 = 160m..10m, 0 = unknown
    int gain = 0;                  // 1-4, 0 = unknown
    QString frequency;             // "Current: 14.200 MHz", or empty
    QString forward;               // "Fwd 0 W    SWR 1.0:1"
    QString supply;                // "PA 35.0 C    13.8 V    2.0 A    Fan: Slow"
    bool follow = false;           // "Follow the radio's band" is on
    QString followWarning;         // the amplifier is not where the radio needs it, empty = nothing wrong
    // The same readings as numbers, for the drawn layouts (amp_board.hpp).
    double forwardWatts = 0.0;
    double swr = 1.0;
    double temperatureC = -1000.0; // below -900 = not reported
    QString current;               // "2.0 A"
    QString extras;                // "13.8 V    2.0 A    Fan: Slow"
};
/// What the amplifier item does: the same commands as the Amplifier window.
struct HudAmplifierHooks {
    std::function<HudAmplifierState()> state;
    std::function<void(bool operate)> setOperate;
    std::function<void(int band)> setBand;
    std::function<void(int gain)> setGain;
    std::function<void()> clearAlarms;
    std::function<void(bool on)> setFollow;
};

/// What the beacon monitor item of a HUD (kind 16) shows besides the schedule (which it works out itself from the clock): whether the Beacon Monitor window's listener is
/// running and, per beacon frequency, the beacon last heard there ("4U1UN  (12:04, +9 dB, New York)", or empty).
struct HudBeaconState {
    bool listening = false;
    QString receiver;              // "RX1" or "RX2": the receiver the Tune and Listen buttons use (chosen in the Beacon Monitor window)
    std::array<QString, 5> lastHeard;
};
/// What the beacon monitor item does: the same commands as the Beacon Monitor window (which is made, hidden, when the item first asks).
struct HudBeaconHooks {
    std::function<HudBeaconState()> state;
    std::function<void(int frequencyIndex)> tune;
    std::function<void(bool on)> setListening;
    std::function<void(int receiver)> setReceiver;   // 1 = RX1, 2 = RX2 (the window's choice; it cannot change while the listener runs)
    std::function<BeaconWindow*()> window;   // the Beacon Monitor window (made when first asked): the map and the log take its results from it
};

/// What the Voice Keyer item of a HUD (kind 18) shows: the recorded clips (their slot numbers and names) and which one is being transmitted.
struct HudVoiceKeyerState {
    bool connected = false;        // the radio is connected and a clip could be sent
    int playingSlot = -1;          // the clip being transmitted now, -1 = none
    std::vector<int> clipSlots;    // the recorded clips, in order
    QStringList names;             // one per slot above
};
/// What the Voice Keyer item does: the same as the Voice Keyer window (a play is the window's Play button, with all its interlocks; the same press stops a clip that is playing).
struct HudVoiceKeyerHooks {
    std::function<HudVoiceKeyerState()> state;
    std::function<void(int slot)> play;
    std::function<void()> stop;
    std::function<void()> openWindow;   // the Voice Keyer window itself (from the HUD's right-click menu)
};

/// What the camera item of a HUD (kind 29) shows.
struct HudCameraState {
    QImage frame;          // the newest picture, empty when the camera is off
    bool running = false;
    bool mirrored = false;
    QString message;       // the Camera window's status line
};
/// What the camera, YouTube chat (kind 30) and PSK Reporter map (kind 31) items need.
struct HudViewHooks {
    std::function<HudCameraState()> camera;      // asking also tells the Camera panel its HUD is on screen, so it stays on
    std::function<void()> cameraStartStop;
    std::function<void()> cameraMirror;
    std::function<QUrl(int kind)> pageUrl;       // empty = nothing to show yet
    std::function<void(int kind)> openWindow;
    std::function<const CtLayoutWidget*()> ctDrawing;   // kind 32: the layout window's drawing, kept up to date
    std::function<void(int page)> ctTouchPage;          // kind 32: a page button on the HUD was clicked
    std::function<std::vector<EffectMeterSource>()> effectMeters;   // kind 41
    std::function<InterfacePanelHooks(PanelStyle, std::function<int()> receiver)> interfacePanel;  // kinds 42 and 43
};

/// Connects a HUD's graphic EQ view (which = 3 RX1, 4 RX2, 5 TX kind) to the same band gains and level meter as the EQ panel in Settings.
struct HudEqHooks {
    std::function<void(EqStyleWidget* view, int kind)> bind;
};

/// One list on a HUD (kinds 6-8): the headings, and the rows newest first; each row carries an id that is handed back when it is clicked.
struct HudListRow {
    QStringList cells;
    int id = -1;
    QString tint;                  // background colour of the row as "#rrggbb" (the DX panel's worked-before colours), empty = none
    QString key;                    // identifies the row for as long as it exists (not its age or position), so a new row can be told from an old one
    bool placeholder = false;       // a "new item" row (VFO Favorites): clicking it adds, it has no delete cross or menu and always stays last
    std::vector<double> sortKeys;   // one per cell: what a click on that column heading sorts by (NaN = sort by the text)
};
struct HudListData {
    QStringList headers;
    QString footer;                 // a line under the rows (DX spots: the latest needed-spot / busy-band alert), empty = none
    quint64 arrived = 0;            // DX spots, Digital Decodes, FreeDV Reporter: how much news has come in (filtered out or not) - each list flashes when it goes up
    int scroll = 0;              // shortwave stations: the scroll that was applied (the asked one kept inside the list)
    std::vector<bool> alignRight;   // per column, the same as in the normal panel
    std::vector<HudListRow> rows;
    QStringList tabs;               // DX spots: the receiver tabs on the title row ("RX1 40m"); the query says which is chosen
};
/// What one HUD list asks for: the columns it shows and the filters it applies (the same filters as the normal panel).
struct HudListQuery {
    int kind = 8;
    int maxRows = 8;
    QStringList columns;                       // column ids (table_data.hpp); empty = the defaults
    QString band = "ALL", mode = "ALL", call;   // DX spots
    bool ft8 = true, ft4 = true, wspr = true, jtty = true, cw = true;   // decodes
    bool swlOnAir = true;   // shortwave stations: only broadcasts scheduled on the air now
    int swlRx = 1;          // shortwave stations: the stations nearest this receiver's frequency are listed (1 or 2)
    int spotRx = 1;         // DX spots: the receiver tab chosen (1 or 2); the list holds that receiver's band
    int scroll = 0;      // rows scrolled with the mouse wheel: shortwave stations = up (-) or down (+) from the stations around the tuned frequency; DX spots = rows skipped from the newest
};
struct HudListHooks {
    std::function<HudListData(const HudListQuery& query)> data;
    std::function<void(int kind, int id)> activate;
    std::function<void(int kind, int id)> activateDouble;   // double-click: what the normal panel does on a double-click (DX spots: tune and prefill the logbook)
    // The buttons on the title row, the same actions as the real window's buttons (VFO Favorites: + Add, Scan; Digital Decodes: Clear). The labels are asked for
    // on every refresh so a toggle (Scan / Stop scan) can change its text.
    std::function<QStringList(int kind)> actions;
    std::function<void(int kind, int index)> runAction;
    // A list whose options have no title-row buttons adds them here: they come first in the HUD's right-click menu. Never anything that transmits.
    std::function<void(int kind, QMenu& menu)> fillMenu;
    std::function<void(int kind, int id, const QPoint& globalPos)> rowMenu;  // right click on a row (VFO Favorites: tune, edit notes, delete)
    std::function<void(int kind, int id)> remove;   // the delete cross at the end of a row (VFO Favorites: frees the slot, after asking)
};

struct CustomMeterSource {
    QString id;                 // stable key saved in the settings
    QString name;               // shown in the picker and used as the default title
    QString unit;               // default unit text, may be empty
    int decimals = 1;
    std::function<const MeterWidget*()> widget;
};

// One entry of the user's custom layout: either a group title (the meters after it, up to the next group title, are shown in that
// group's own floating window) or a meter.
struct CustomMeterItem {
    bool group = false;       // a group title rather than a meter
    int columns = 0;          // button rows only: columns of the button grid, 0 = automatic
    int rows = 0;             // button rows only: rows of the button grid, 0 = automatic (more rows are added if the buttons do not fit)
    bool fillDown = false;    // button rows only: fill column by column instead of row by row
    int kind = 0;             // 0 = a meter, 1 = band buttons, 2 = mode buttons, 3 = RX1 graphic EQ, 4 = RX2 graphic EQ, 5 = TX graphic EQ,
                              // 6 = Digital Decodes list, 7 = VFO Favorites list, 8 = DX spots list,
                              // 9 = on/off buttons (NR, NB, Notch...)
                              // 10 = TX spectrum (the real TX spectrum window's content)
                              // 11 = rotator (compass dial, numeric readout and the Go / CCW / STOP / CW buttons)
                              // 12 = antenna switch (status, Auto and one button per antenna port; "columns" sets the button columns)
                              // 13 = amplifier (status, Operate, band and gain buttons, Clear Alarms and the readings)
                              // 14 = shortwave station list (EiBi schedule; filterBand = a shortwave band name or ALL, filterCall = text filter)
                              // 15 = live map (the world map with the live DX spots, your home, the grey line; heightPx = its height; a click on a spot tunes RX1)
                              // 18 = voice keyer (one button per recorded clip; transmits, so by default an Arm button must be pressed first; columns = button columns)
                              // 22 = CW skimmer list (the CW Skimmer window's lines; a click tunes RX1 there in CW)
                              // 23-28 = the lists of Where I'm Heard, Slices, TX Log, Reminders and Events, Logbook Stats and Live captions
                              // 29-31 = camera, YouTube chat and PSK Reporter map (heightPx = the picture's or page's height)
                              // 21 = PureSignal badge (off / ready / learning / corrected / adjusting / over-drive / paused, with a small graphic)
                              // 19 = QSL card slide show (the pictures in the folder chosen in View > QSL Cards; a click shows the next card)
                              // 16 = beacon monitor (the NCDXF beacon on air now and next on each of the five frequencies, a click tunes, a Listen button)
    QStringList toggles;      // on/off buttons only: the toggle ids shown (table_data.hpp), empty = all
    bool rotDial = true;      // rotator only: show the compass dial
    bool rotNumeric = true;   // rotator only: show the big numeric azimuth
    int rotStyle = 0;         // rotator only: the look of the compass dial (RotatorDialWidget::StyleNames)
    bool antAuto = true;      // antenna switch only: show the Auto (band-follow) button
    bool antWifi = true;      // antenna switch only: show the WiFi line
    bool ampControls = true;  // amplifier only: show the band, gain and Clear Alarms buttons
    bool ampReadings = true;  // amplifier only: show the power / SWR / temperature / supply readings
    bool beaconMap = false;   // beacon monitor only: show the beacon map (heightPx = its height)
    bool beaconLog = false;   // beacon monitor only: show the latest results (maxRows = how many)
    bool vkRequireArm = true; // voice keyer only: a clip is sent only after the Arm button (the safeguard: a clip button transmits)
    int vkArmSecs = 10;       // voice keyer only: how long Arm stays on, in seconds
    int qslSeconds = 8;       // QSL cards only: how long each card stays up, in seconds (heightPx = the picture's height, showHeader = the card's file name)
    int maxRows = 8;          // lists only: how many rows are shown
    QStringList listColumns;  // lists only: the column ids shown (table_data.hpp), empty = the defaults
    QString filterBand = "ALL", filterMode = "ALL", filterCall;   // DX spots list only, the same filters as the DX panel
    bool decFt8 = true, decFt4 = true, decWspr = true, decJtty = true, decCw = true;   // decodes list only: which modes are listed
    bool swlOnAir = true;     // shortwave list only: only broadcasts scheduled on the air now
    int swlRx = 1;            // shortwave list only: list the stations nearest this receiver (1 or 2)
    int globeSpin = 60;       // live map only: how fast the 3D globe turns by itself, 0 = still to 100 = fastest (the Maps window's slider scale)
    bool mapChoice = true;   // live map only: buttons on the HUD to switch between the maps
    int mapType = 0;         // live map only: 0 = the Coverage map (native), 1 = the web Live Map (spots), 2 = the web Propagation Map, 3 = the 3D globe
    bool showHeader = true;   // lists only: the column headings
    bool clickToTune = false; // lists only: a click on a row tunes the receiver to it (favorites and spots; decodes use the frequency heard)
    int eqStyle = 0;          // EQ items only: look 0-8 (A to I, see EqStyleWidget)
    bool eqGradient = false;  // EQ items only: gradient fills
    bool eqAnimate = true;    // EQ items only: bands glide and show the live band levels
    int heightPx = 200;       // EQ items only: height of the EQ
    QString id;               // groups only: stable key for the group's saved window position and start-up choice
    QString title;            // the group title, or the meter's own title
    QString source;           // meters only: CustomMeterSource::id
    double min = 0.0;
    double max = 100.0;
    QString unit;
    int decimals = 1;
    bool peakHold = true;     // the short white peak-hold marker
    bool stickyPeak = false;  // the amber marker that stays until the meter is clicked
    // Colour zones: above warnAbove the meter turns amber, above alarmAbove red (when switched on).
    bool warnOn = false;
    double warnAbove = 0.0;
    bool alarmOn = false;
    double alarmAbove = 0.0;
    // A meter's own font and size (2026-10-20): when ownFont is off the meter uses its group's font settings.
    bool ownFont = false;
    QString fontFamily;       // empty = the default font
    int sizePercent = 100;    // scales the meter and its text together
    QString style;            // meter style for this meter only; empty = its group's, else the app's (Settings > Display)
};

} // namespace hl2::gui
