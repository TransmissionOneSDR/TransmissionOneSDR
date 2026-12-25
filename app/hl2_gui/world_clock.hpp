#pragma once

#include <functional>
#include <utility>
#include <vector>

#include <QByteArray>
#include <QColor>
#include <QDateTime>
#include <QString>
#include <QWidget>

#include "tuning_dial_window.hpp"   // DialFace, DialLook and PaintDialFace

class QContextMenuEvent;
class QMenu;
class QPaintEvent;

namespace hl2::gui {

/// A place a world clock shows: the name on the dial and its IANA time zone ("Europe/London").
struct WorldPlace {
    QString name;
    QByteArray zone;
    bool operator==(const WorldPlace&) const = default;
};

/// The places the user chose (QSettings worldClock/places), or the starting set when none has been chosen.
[[nodiscard]] std::vector<WorldPlace> LoadWorldPlaces();
void SaveWorldPlaces(const std::vector<WorldPlace>& places);

/// Where the city a zone is named after is (latitude, longitude), for the main cities; empty for the rest.
[[nodiscard]] std::optional<std::pair<double, double>> ZonePosition(const QByteArray& zone);

/// Is the sun up there now? By the sun where the position is known, else 6am to 6pm local time.
[[nodiscard]] bool IsDayThere(const QByteArray& zone, const QDateTime& utc);

/// Tap a clock to show that place on the Loupedeck CT: the app supplies how to ask the CT.
void SetCtPlacePicker(std::function<void(const QString&)> picker);

/// A time zone as "Add a place..." lists it.
struct ZoneChoice {
    QString label;       // "India: Kolkata"
    QString suggested;   // the name offered for the clock: the country where it has one zone, else the city
    QByteArray zone;
};
/// Every time zone, in order of country.
[[nodiscard]] std::vector<ZoneChoice> ZoneChoices();

/// The place the Loupedeck CT's world clock screen is showing, so the clocks in the app can ring it; empty when it is not
/// showing that screen. The name is as the CT sends it.
void SetCtWorldPlace(const QString& name);
/// Which of these places that is, or -1.
[[nodiscard]] int CtWorldPlaceIn(const std::vector<WorldPlace>& places);

/// What the round screen shows for a place: the ring is the seconds of the minute.
[[nodiscard]] DialFace WorldClockFace(const WorldPlace& place, const QDateTime& utc);

/// The clock face with hands, for a face made by WorldClockFace (or ContactFace). The painter is left as it was.
void PaintClockHands(QPainter& painter, const QRectF& circle, const DialFace& face, bool seeThrough = false);

/// One clock inside `circle` (a square). Needle draws hands; the other looks are the round screen's own, so they match the other dials.
void PaintWorldClock(QPainter& painter, const QRectF& circle, const WorldPlace& place, const QDateTime& utc, DialLook look,
                     bool seeThrough = false);

/// All the chosen places as round clocks, arranged to be as large as the space allows, with one more for the station last
/// entered in the log or picked from a spot. Right-click: Dial look and Places.
class WorldClockWidget : public QWidget {
public:
    explicit WorldClockWidget(QWidget* parent = nullptr);

    /// Where this widget keeps its look, so a HUD item and a window can differ.
    void SetLookKey(const QString& key);
    /// On a see-through HUD the black discs are left out.
    void SetSeeThrough(bool on);

    /// How the clocks, or the digital list, are set out (user, 2026-12-14). Each view keeps its own choice: 0 = as large as the space allows, a figure above 0 = that many
    /// columns, below 0 = that many rows. Saved beside the look (the window and the HUD share both).
    void SetLayoutChoice(int choice);
    [[nodiscard]] int LayoutChoice() const { return _list ? _listLayout : _layoutChoice; }
    /// A digital list, one line a place, in place of the round clocks. Saved beside the look. A window shrinks to fit the
    /// list, and goes back to its earlier size with the clocks.
    void SetList(bool on);
    [[nodiscard]] bool IsList() const { return _list; }
    static constexpr int kRowHeight = 26;   // of the list
    static constexpr int kColumnWidth = 320;   // of the list, when the window sizes itself
    /// Columns and rows for `count` clocks in a space this size.
    [[nodiscard]] std::pair<int, int> Grid(int count, int widthPx, int heightPx) const;
    /// The height the clocks need at this width, no more than `mostPx`: all of it when the layout is automatic.
    [[nodiscard]] int HeightFor(int widthPx, int mostPx) const;
    std::function<void()> layoutChanged;   // the grid is a different shape: a HUD fits itself again

    std::function<void(QMenu&)> extraMenu;   // whoever holds the clocks adds its own entries here
    /// Dial look and the places, for a menu that is not this widget's own (a HUD's).
    void FillMenu(QMenu& menu);

    [[nodiscard]] QSize sizeHint() const override { return {600, 400}; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;   // the look spot, or the mouse wheel pressed: the next look

private:
    void UseLook(DialLook look);
    [[nodiscard]] int Count() const;   // the places, and the station last logged
    void NoticeShape();
    void ApplyMinimumSize();
    void FitWindowToList();
    int _listLayout = 0;
    void PaintList(QPainter& painter, const QDateTime& utc);
    [[nodiscard]] QColor FlashColour() const;   // the accent, a HUD's own where it has one
    bool _flashing = false;   // the Contact clock was lit when last looked at
    bool _list = false;
    bool _made = false;   // the constructor is done: from here on a window resizes itself to its view
    void ResizeForView();
    int _layoutChoice = 0;
    std::pair<int, int> _shape{0, 0};   // the layout choice and clock count last told to a HUD
    std::vector<QRectF> _dials;   // where each clock was last drawn
    void Store(std::vector<WorldPlace> places);

    std::vector<WorldPlace> _places;
    int _settingsTicks = 0;   // timer ticks since the settings were last asked
    qint64 _second = 0;   // the second last drawn: the hands move once a second
    QString _lookKey;
    DialLook _look = DialLook::Needle;
    bool _seeThrough = false;
};

} // namespace hl2::gui
