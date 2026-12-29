#pragma once

#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <vector>

#include <QMainWindow>
#include <QPointer>
#include <QString>

#include "custom_meter_source.hpp"
#include "hud_resize.hpp"

class QCheckBox;
class QHBoxLayout;
class QListWidget;
class QMenu;
class QCloseEvent;
class QHideEvent;
class QLabel;
class QMouseEvent;
class QResizeEvent;
class QShowEvent;
class QTimer;
class QVBoxLayout;
class QWidget;

// Custom Meters (2026-10-20, user request: let the user make up their own meters, with their own group titles; every group is its own
// floating window). This panel is Settings > Display > Custom Meters, where the layout is managed: the user adds meters (pick a reading
// from everything the app measures, give it a title, range, unit and optional peak markers) and group titles, and can move, edit and
// delete them. Each group title opens its own floating window (CustomMeterGroupWindow) holding the meters under it, up to the next group
// title; each group has a "Show window" tick and an "Open at start-up" tick here. Meters above the first group title are shown in the
// panel itself. Every meter is an ordinary MeterWidget, so the chosen meter design (Settings > Display) applies to them too.
namespace hl2::gui {

class MainWindow;
class MeterWidget;
class HudChoiceStrip;
class HudListWidget;
class HudSpectrumItem;
class HudRotatorItem;
class HudAntennaItem;
class HudAmplifierItem;
class HudMapItem;
class HudBeaconItem;
class HudVoiceKeyerItem;
class HudViewItem;
class HudQslItem;
class HudSstvItem;
class EqStyleWidget;

using CustomMeterSourceLookup = std::function<const CustomMeterSource*(const QString& id)>;

// HUD and custom meter text is plain: not bold and with no outline (user, 2026-11-27; no options). Backing is what keeps it readable.
inline constexpr bool kHudBoldText = false;
inline constexpr bool kHudTextOutline = false;

/// How a group is shown (2026-10-20, HUD meters): in its own window, or as a see-through "HUD" laid over the RX1 or RX2 spectrum.
struct CustomMeterGroupDisplay {
    int mode = 0;            // 0 = own window, 1 = HUD over the RX1 spectrum, 2 = HUD over the RX2 spectrum
    int dock = 0;            // 0 = not docked, 1 = shown inside the RX Meters window, 2 = inside the TX Meters window (then mode is 0)
    int opacityPercent = 85; // HUD only
    bool clickThrough = false; // HUD only: mouse clicks pass through to the spectrum (the HUD cannot be dragged while this is on)
    int widthPx = 280;       // HUD only
    QString fontFamily;      // empty = the default font
    int sizePercent = 100;   // scales the meters and their text together
    double ownScale = 1.0;   // how far the HUD's grip has scaled it: applied to meters that have a size of their own
    int titlePercent = 100;  // headings and meter names: their own size, the same for every group until changed
    QString meterStyle;      // empty = the app-wide meter style
    int backingPercent = 35;  // HUD only: a translucent dark panel behind each meter
    bool onTopOfAll = false;  // HUD only: stay in front of every program, not just this one's windows
    int showWhen = 0;         // 0 = always, 1 = only while transmitting, 2 = only while receiving
    bool lockItems = false;   // HUD only: the items cannot be pulled out or reordered with Ctrl + drag (the HUD still moves as one)
    bool lockPosition = false; // HUD only: the HUD cannot be dragged (nor its items Ctrl + dragged) but its buttons and controls still work
    bool freeDesktop = true;   // HUD only: placed by screen position, so it can be dragged off the spectrum onto the desktop or another monitor (on by default since 2026-11-30)
};
/// A HUD item that was Ctrl + dragged and dropped: its group, its index in the group, the drop point on screen and where on the item it was held.
using CustomMeterItemDropped = std::function<void(const QString& groupId, int indexInGroup, const QPoint& globalPos, const QPoint& hotSpot)>;
using CustomMeterAnchorLookup = std::function<QWidget*(int rx)>;   // the spectrum a HUD sits on (null while it is not shown)
using CustomMeterTxLookup = std::function<bool()>;   // true while the radio is transmitting

/// One group's floating window: a title and its meters, updated every 100 ms. Hide-not-close, position remembered per group. In HUD mode
/// it is a frameless see-through window that follows the spectrum it is laid over, and can be dragged to a new spot.
class HudSpotLayer;

/// What a HUD showing the FreeDV Reporter adds to its right-click menu (set once by the main window).
void SetHudFreeDvMenu(std::function<void(QMenu&)> fill);

class CustomMeterGroupWindow : public QMainWindow {
public:
    CustomMeterGroupWindow(const QString& groupId, CustomMeterSourceLookup lookup, CustomMeterAnchorLookup anchors, CustomMeterTxLookup txActive,
                           std::function<void()> onUserClosed, QWidget* parent);

    ~CustomMeterGroupWindow() override;
    void SetContent(const QString& title, const std::vector<CustomMeterItem>& meters);
    void SetItemDroppedHandler(CustomMeterItemDropped handler) { _onItemDropped = std::move(handler); }
    /// Right-click on the window (own window, HUD or docked) shows the group's options. `changed` is told after one was changed there, `allOptions` opens Settings.
    void SetOptionsMenuHandlers(std::function<void()> changed, std::function<void()> allOptions) { _onOptionsChanged = std::move(changed); _onAllOptions = std::move(allOptions); }
    /// Told when another look is picked for a graphic EQ item from the right-click menu (group id, the item's index in the group).
    void SetEqLookHandler(std::function<void(const QString& groupId, int indexInGroup, int look, bool gradient, bool animate)> handler) { _onEqLook = std::move(handler); }
    /// Told when the user presses "Delete this empty group" on a group window that holds no items, so a leftover empty window can be got rid of from the window itself.
    void SetDeleteEmptyHandler(std::function<void(const QString& groupId)> handler) { _onDeleteEmpty = std::move(handler); }
    void SetEqHooks(std::function<const HudEqHooks*()> hooks) { _eqHooks = std::move(hooks); }
    /// Told when the antenna switch's columns or extra lines are picked from the right-click menu.
    void SetAntennaOptionHandler(std::function<void(const QString& groupId, int indexInGroup, int columns, bool showAuto, bool showWifi)> handler) { _onAntennaOptions = std::move(handler); }
    /// Told when the voice keyer's button columns or Arm time are picked from the right-click menu (group id, the item's index in the group).
    void SetVoiceKeyerOptionHandler(std::function<void(const QString& groupId, int indexInGroup, int columns, int armSecs)> handler) { _onVoiceKeyerOptions = std::move(handler); }
    void SetListHooks(std::function<const HudListHooks*()> hooks) { _listHooks = std::move(hooks); }
    void SetSpectrumHooks(std::function<const HudSpectrumHooks*()> hooks) { _spectrumHooks = std::move(hooks); }
    void SetRotatorHooks(std::function<const HudRotatorHooks*()> hooks) { _rotatorHooks = std::move(hooks); }
    void SetAntennaHooks(std::function<const HudAntennaHooks*()> hooks) { _antennaHooks = std::move(hooks); }
    void SetAmplifierHooks(std::function<const HudAmplifierHooks*()> hooks) { _amplifierHooks = std::move(hooks); }
    void SetMapHooks(std::function<const HudMapHooks*()> hooks) { _mapHooks = std::move(hooks); }
    void SetBeaconHooks(std::function<const HudBeaconHooks*()> hooks) { _beaconHooks = std::move(hooks); }
    void SetVoiceKeyerHooks(std::function<const HudVoiceKeyerHooks*()> hooks) { _voiceKeyerHooks = std::move(hooks); }
    void SetViewHooks(std::function<const HudViewHooks*()> hooks) { _viewHooks = std::move(hooks); }
    /// Told when the user picks another map on a live map item of this HUD (group id, the item's index in the group, the map type), so the choice can be saved.
    void SetMapTypeHandler(std::function<void(const QString& groupId, int indexInGroup, int type)> handler) { _onMapType = std::move(handler); }
    /// Where a group set to "Inside the RX / TX Meters window" is shown: gives the row in that window (1 = RX, 2 = TX), or null. The group's own content is moved into it and back.
    void SetDockHostLookup(std::function<QWidget*(int which)> lookup) { _dockHost = std::move(lookup); }
    void CommitPosition();                                // remembers where the HUD now is, as fractions of its spectrum
    [[nodiscard]] QWidget* ItemWidget(int index) const;
    [[nodiscard]] int ItemIndexAt(const QPoint& windowPos) const;
    [[nodiscard]] std::vector<int> ItemCentersY() const;   // screen y of the middle of each item, for working out where a dropped item goes
    void PlaceAt(double x, double y);                      // moves the whole HUD (fractions of its spectrum) and remembers it
    void SetChoiceHooks(std::function<const HudChoiceHooks*()> hooks) { _choiceHooks = std::move(hooks); }
    /// Whether the user wants this group on screen (the "Show window" tick). A HUD is only actually visible while its spectrum is.
    void SetWanted(bool wanted);
    /// The group is gone for good: hide without saving a position under its (removed) id.
    void HideForRemoval() { _noGeometrySave = true; hide(); }
    [[nodiscard]] bool Wanted() const { return _wanted; }
    /// Preview: the meters swing between their minimum and maximum with test values (and the show-only-on-transmit/receive choice is ignored),
    /// so the HUD styles can be looked at without the radio. Never saved.
    void SetPreview(bool on);
    /// Where a HUD that has no saved position starts: groups are stacked down the spectrum by `slot` instead of all on top of each other.
    void SetDefaultSlot(int slot);
    [[nodiscard]] bool Preview() const { return _preview; }
    /// A HUD on screen whose position the user has never set: the manager stacks these one below the other by their real heights.
    [[nodiscard]] bool IsUnplacedHud() const { return _display.mode != 0 && !_hudPlaced && isVisible(); }
    [[nodiscard]] int HudMode() const { return _display.mode; }
    [[nodiscard]] bool IsHudOnScreen() const { return _display.mode != 0 && isVisible(); }
    [[nodiscard]] double HudY() const { return _hudY; }
    [[nodiscard]] double HudHeightFraction() const;   // this HUD's height as a fraction of the spectrum it sits on
    void SetDefaultY(double y) { _hudY = std::clamp(y, 0.02, 0.92); }
    [[nodiscard]] double HudX() const { return _hudX; }
    void SetDefaultPos(double x, double y) { _hudX = std::clamp(x, 0.0, 0.9); _hudY = std::clamp(y, 0.02, 0.92); }
    /// True while this group is on screen as a HUD and one of its meters follows `sourceId` (for example "rx1.smeter").
    [[nodiscard]] bool ShowsSourceAsHud(const QString& sourceId) const;
    /// True while this group is switched on as a HUD over receiver `rx` and holds band buttons (kind 1) or mode buttons (kind 2).
    [[nodiscard]] bool ShowsSignal(int rx) const;   // this HUD or meter window is showing that receiver's signal strength
    [[nodiscard]] bool ShowsChoiceAsHud(int kind, int rx) const;
    /// True while this group's window is on screen and one of its meters follows `sourceId` (HUD or own window).
    [[nodiscard]] bool UsesSource(const QString& sourceId) const;
    /// Re-reads the group's display settings (mode, opacity, width, lock) and applies them.
    void ApplyDisplay();

    static CustomMeterGroupDisplay ReadDisplay(const QString& groupId);
    /// The Size and Width this HUD starts with: what "Reset size" and a double-click on its grip put back.
    static HudScale DefaultHudScale(const QString& groupId, const QString& title);

protected:
    void closeEvent(QCloseEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void ShowOptionsMenu(const QPoint& globalPos);
    void Tick();
    void StartItemDrag(int index, const QPoint& windowPos);
    void FinishItemDrag(bool cancelled);
    void StyleMeters();   // the group's font, size and bold applied to its meters
    QString HudAccentName() const;
    void UpdateVisibility();
    void EmbedInto(QWidget* host);   // docked: the content goes into the RX / TX Meters window custom meter row
    void Unembed();                  // and back into this group's own window
    [[nodiscard]] bool DockedVisible() const;
    void PositionOnAnchor();
    // The corner grip (hud_resize.hpp): shown while the mouse is over a HUD that can be moved.
    void UpdateGrip();
    void PlaceGrip();
    void FitHud();   // a HUD is exactly as big as its contents (not QWidget::adjustSize, which stops at two thirds of the screen)
    void BeginResize();
    void DragResize(const QPoint& drag);
    void ApplyResize();          // draws the latest drag
    void EndResize(bool moved);
    void ResetSize();
    HudResizeGrip* _grip = nullptr;
    QTimer* _resizeTimer = nullptr;   // draws at most every 40 ms while dragging: maps and spectra are costly to redraw
    HudScale _resizeStart;
    HudScale _resizeNow;
    double _resizeStartOwnScale = 1.0;
    QSize _resizeStartPx;
    QSize _resizeMaxPx;
    bool _resizePending = false;

    QString _groupId;
    CustomMeterSourceLookup _lookup;
    CustomMeterAnchorLookup _anchors;
    CustomMeterTxLookup _txActive;
    std::function<void()> _onUserClosed;
    std::function<void(const QString&)> _onDeleteEmpty;
    std::function<void()> _onOptionsChanged;
    std::function<void()> _onAllOptions;
    std::function<void(const QString&, int, int, bool, bool)> _onEqLook;
    std::function<void(const QString&, int, int, int)> _onVoiceKeyerOptions;
    std::function<void(const QString&, int, int, bool, bool)> _onAntennaOptions;
    std::vector<CustomMeterItem> _items;
    std::vector<MeterWidget*> _meters;          // parallel to _items; null for a band / mode button row
    std::vector<HudListWidget*> _lists;         // parallel to _items; null unless the item is a list
    std::function<const HudListHooks*()> _listHooks;
    std::vector<HudSpectrumItem*> _spectra;     // parallel to _items; null unless the item is the TX spectrum
    std::function<const HudSpectrumHooks*()> _spectrumHooks;
    std::vector<HudRotatorItem*> _rotators;     // parallel to _items; null unless the item is the rotator
    std::vector<HudAntennaItem*> _antennas;     // parallel to _items; null unless the item is the antenna switch
    std::vector<HudAmplifierItem*> _amps;       // parallel to _items; null unless the item is the amplifier
    std::function<const HudRotatorHooks*()> _rotatorHooks;
    std::function<const HudAntennaHooks*()> _antennaHooks;
    std::function<const HudAmplifierHooks*()> _amplifierHooks;
    std::vector<HudMapItem*> _maps;             // by item index (a map item sets its own slot; shorter than _items, null where there is none)
    std::vector<HudQslItem*> _qsls;              // by item index like _maps (shorter than _items, null where there is none)
    std::vector<HudSstvItem*> _sstvs;            // by item index like _maps (shorter than _items, null where there is none)
    std::vector<HudVoiceKeyerItem*> _keyers;     // by item index like _maps (shorter than _items, null where there is none)
    std::vector<HudBeaconItem*> _beacons;       // by item index like _maps (shorter than _items, null where there is none)
    std::function<const HudMapHooks*()> _mapHooks;
    std::function<const HudBeaconHooks*()> _beaconHooks;
    std::function<const HudVoiceKeyerHooks*()> _voiceKeyerHooks;
    std::function<const HudViewHooks*()> _viewHooks;
    std::vector<HudViewItem*> _views;            // camera / web page items, by item index like _maps
    std::function<void(const QString&, int, int)> _onMapType;
    void AcquireSpectra();   // takes the real TX spectrum into this window (while it is on screen)
    void ReleaseSpectra();   // gives it back (before the window hides or its items are rebuilt)
    std::vector<EqStyleWidget*> _eqViews;       // parallel to _items; null unless the item is a graphic EQ
    std::function<const HudEqHooks*()> _eqHooks;
    std::vector<HudChoiceStrip*> _strips;       // parallel to _items; null for a meter
    std::function<const HudChoiceHooks*()> _choiceHooks;
    size_t _stripTick = 0;
    CustomMeterItemDropped _onItemDropped;
    int _dragItem = -1;      // the item being Ctrl + dragged, -1 when none
    QPoint _dragHot;
    QLabel* _ghost = nullptr;   // the picture that follows the pointer
    QWidget* _content = nullptr;
    QPointer<QWidget> _contentGuard;   // (null once the content has gone down with a window it was docked in)
    QPointer<QWidget> _dockedTo;       // the row of the RX / TX Meters window the content is in now
    std::function<QWidget*(int)> _dockHost;
    QVBoxLayout* _layout = nullptr;
    QTimer* _timer = nullptr;
    CustomMeterGroupDisplay _display;
    HudSpotLayer* _spotLayer = nullptr;   // spot names behind a HUD, drawn again over it
    bool _wanted = false;
    bool _dragging = false;
    bool _preview = false;
    bool _noGeometrySave = false;   // set while ApplyDisplay hides the window to change its type: that hide must not save a geometry
    int _raiseTicks = 0;
    QPoint _dragOffset;
    double _hudX = 0.02, _hudY = 0.05;   // where the HUD sits on its spectrum, as fractions of the spectrum's size
    bool _hudPlaced = false;   // the user dragged it (a position is saved)
    QPoint _deskPos;           // the screen position of a free-on-desktop HUD
    bool _deskPlaced = false;  // such a position is saved
};

class CustomMetersPanel : public QWidget {
public:
    explicit CustomMetersPanel(MainWindow* mainWindow, QWidget* parent = nullptr);
    /// Steps the layout (or a HUD's place) back to before the last edit; false when there is nothing to undo. View > Undo HUD Change.
    bool UndoLastChange();
    ~CustomMetersPanel() override;

    CustomMetersPanel(const CustomMetersPanel&) = delete;
    CustomMetersPanel& operator=(const CustomMetersPanel&) = delete;

    /// Shows the HUD that stands in for a window (`key` as given to OfferHudInOptionsMenu) over RX1 / RX2. The group is made the first
    /// time and used again after that, so its place, size and look are kept. It is also set to open at start-up. False: unknown key.
    bool ShowAsHud(const QString& key, int rx);
    /// Hides the HUD that stands in for a window (as its own close does), and whether one is on screen.
    void HideHud(const QString& key);
    [[nodiscard]] bool IsHudShown(const QString& key) const;
    /// Shows the groups that are ticked "Open at start-up" (called once at launch; this window itself stays hidden).
    void OpenStartupGroups();

    /// Hides every group window (at quit, so each saves its position); what is wanted at the next start is a separate saved choice.
    void HideGroupWindows();
    /// Hides the program's own signal meter of RX1 / RX2 while a HUD, a meter window or RX Meters shows that receiver's signal, and
    /// puts it back afterwards.
    void UpdateOriginalSignalMeters();

    /// Where a HUD for RX1 / RX2 sits: the spectrum area (null while it is not shown).
    void SetAnchorLookup(CustomMeterAnchorLookup anchors) { _anchors = std::move(anchors); }
    /// The band and mode button rows of a HUD (tester build).
    void SetChoiceHooks(HudChoiceHooks hooks) { _choiceHooks = std::move(hooks); }
    /// The graphic EQ items of a HUD.
    void SetEqHooks(HudEqHooks hooks) { _eqHooks = std::move(hooks); }
    /// The Digital Decodes, VFO Favorites and DX spots lists of a HUD.
    void SetListHooks(HudListHooks hooks) { _listHooks = std::move(hooks); }
    /// The TX spectrum item of a HUD.
    void SetSpectrumHooks(HudSpectrumHooks hooks) { _spectrumHooks = std::move(hooks); }
    /// The rotator item of a HUD.
    void SetRotatorHooks(HudRotatorHooks hooks) { _rotatorHooks = std::move(hooks); }
    /// The antenna switch item of a HUD.
    void SetAntennaHooks(HudAntennaHooks hooks) { _antennaHooks = std::move(hooks); }
    /// The amplifier item of a HUD.
    void SetAmplifierHooks(HudAmplifierHooks hooks) { _amplifierHooks = std::move(hooks); }
    /// The live map item of a HUD.
    void SetMapHooks(HudMapHooks hooks) { _mapHooks = std::move(hooks); }
    void SetBeaconHooks(HudBeaconHooks hooks) { _beaconHooks = std::move(hooks); }
    void SetVoiceKeyerHooks(HudVoiceKeyerHooks hooks) { _voiceKeyerHooks = std::move(hooks); }
    void SetViewHooks(HudViewHooks hooks) { _viewHooks = std::move(hooks); }
    /// Whether the radio is transmitting, for the groups set to show only on transmit or only on receive.
    void SetTxStateLookup(CustomMeterTxLookup txActive) { _txActive = std::move(txActive); }

protected:
    void showEvent(QShowEvent* event) override;

private:
    void ShowAllOptions();   // opens Settings on this page
    void EnsureLoaded();   // the meters it follows are built on first use, so the layout is read when first needed
    void Load();
    void SeedDefaults();
    void Save() const;
    void Rebuild();
    void BuildDetail();   // the right-hand side: the group chosen in the list
    void PlaceNewItem(const CustomMeterItem& item);
    void SyncGroupWindows();
    void Tick();
    bool EditMeterDialog(CustomMeterItem& item, bool isNew);
    void AddMeter();
    void AddGroup();
    bool EditChoiceDialog(CustomMeterItem& item);   // title and grid of a band / mode button row
    int GroupHeaderIndex(const QString& groupId) const;
    int GroupItemCount(int headerIndex) const;
    void DropEmptyFloatGroup(const QString& groupId);
    void MoveItemToGroup(int sourceIndex, const QString& targetGroupId, int indexInTarget);
    void FloatItem(int sourceIndex, const QString& sourceGroupId, double x, double y);
    void ItemDropped(const QString& groupId, int indexInGroup, const QPoint& globalPos, const QPoint& hotSpot);
    void MoveRowTo(int source, int target, bool after);
    void AddChoiceButtons(int kind);   // 1 = band buttons, 2 = mode buttons, 9 = on/off buttons
    HudChoiceHooks _choiceHooks;
    HudEqHooks _eqHooks;
    HudListHooks _listHooks;
    HudSpectrumHooks _spectrumHooks;
    HudRotatorHooks _rotatorHooks;
    HudAntennaHooks _antennaHooks;
    HudAmplifierHooks _amplifierHooks;
    HudMapHooks _mapHooks;
    HudBeaconHooks _beaconHooks;
    HudVoiceKeyerHooks _voiceKeyerHooks;
    HudViewHooks _viewHooks;
    void AddViewItem(int kind);                  // 29 = camera, 30 = YouTube chat, 31 = PSK Reporter map
    bool EditViewDialog(CustomMeterItem& item);
    bool EditMapDialog(CustomMeterItem& item);   // title and height of the live map item
    void AddMapItem();
    void AntennaOptionsChosen(const QString& groupId, int indexInGroup, int columns, bool showAuto, bool showWifi);   // from a HUD's right-click menu
    void VoiceKeyerOptionsChosen(const QString& groupId, int indexInGroup, int columns, int armSecs);   // from a HUD's right-click menu
    void EqLookChosen(const QString& groupId, int indexInGroup, int look, bool gradient, bool animate);   // from a HUD's right-click menu
    void MapTypeChosen(const QString& groupId, int indexInGroup, int type);   // the map switcher on a HUD was used: remember the choice in the layout
    bool EditRotatorDialog(CustomMeterItem& item);   // title, dial size and which readouts the rotator item shows
    void AddRotatorItem();
    bool EditAntennaDialog(CustomMeterItem& item);   // title, columns of port buttons and which extra lines the antenna switch item shows
    void AddAntennaItem();
    bool EditAmplifierDialog(CustomMeterItem& item);   // title, band columns and which parts the amplifier item shows
    void AddAmplifierItem();
    bool EditBeaconDialog(CustomMeterItem& item);   // the title
    void AddBeaconItem();
    bool EditVoiceKeyerDialog(CustomMeterItem& item);   // title, columns and the arming safeguard
    void AddVoiceKeyerItem();
    bool EditQslDialog(CustomMeterItem& item);   // title, height, how often the card changes and the card's name
    void AddQslItem();
    bool EditPureSignalDialog(CustomMeterItem& item);   // just the title
    void AddPureSignalItem();
    bool EditSstvDialog(CustomMeterItem& item);   // title, height and the mode and progress line
    void AddSstvItem();
    bool EditSpectrumDialog(CustomMeterItem& item);   // title and height of the TX spectrum item
    void AddSpectrumItem();
    bool EditListDialog(CustomMeterItem& item);   // rows, headings and click-to-tune of a list item
    void AddListItem(int kind);                   // 6 = Digital Decodes, 7 = VFO Favorites, 8 = DX spots
    bool EditEqDialog(CustomMeterItem& item);   // look, gradient, animation and height of a graphic EQ item
    void AddEqItem(int kind);                  // 3 = RX1, 4 = RX2, 5 = TX graphic EQ
    void EditItem(int index);
    void MoveItem(int index, int delta);
    void DeleteItem(int index);
    void RemoveGroup(int index);   // asks, then removes a group window (with its meters, or leaving them) and its saved settings
    void AddSuggestedGroups();   // adds ready-made HUD groups: overload watch (receive) and mic and compression (transmit)
    std::vector<double> _stackSignature;   // what the last stacking pass saw; an unchanged signature skips the pass
    void StackUnplacedHuds();   // HUDs without a saved position are stacked down the spectrum by their real heights, so none covers another
    [[nodiscard]] const CustomMeterSource* FindSource(const QString& id) const;

    MainWindow* _mainWindow;   // not owned
    std::vector<CustomMeterSource> _sources;
    std::vector<CustomMeterItem> _items;
    std::vector<MeterWidget*> _meters;   // parallel to _items: only meters above the first group title are shown here (others null)
    std::map<QString, std::unique_ptr<CustomMeterGroupWindow>> _groupWindows;   // by group id
    std::map<QString, QCheckBox*> _showChecks;   // the "Show window" tick of each group row, by group id
    QWidget* _content = nullptr;
    QVBoxLayout* _contentLayout = nullptr;
    QListWidget* _groupList = nullptr;
    QHBoxLayout* _footerLayout = nullptr;
    QMenu* _addMenu = nullptr;
    QString _selectedGroup;   // the group shown on the right; empty = the meters above the first group
    QTimer* _timer = nullptr;
    bool _loaded = false;
    CustomMeterAnchorLookup _anchors;
    CustomMeterTxLookup _txActive;
};

} // namespace hl2::gui
