// World clocks and the contact's local time (2026-12-12).
#include <QApplication>
#include <QElapsedTimer>
#include <QSettings>
#include <QDateTime>
#include <QTimeZone>
#include <catch2/catch_test_macros.hpp>

#include "contact_time.hpp"
#include "world_clock.hpp"

using namespace hl2::gui;

namespace {
QDateTime Winter() { return QDateTime(QDate(2026, 1, 15), QTime(12, 0), QTimeZone::UTC); }
}  // namespace

TEST_CASE("A world clock face shows the place's own time", "[worldclock]") {
    const DialFace face = WorldClockFace({"Tokyo", "Asia/Tokyo"}, Winter());
    CHECK(face.header == "Tokyo");
    CHECK(face.main == "21:00");
    CHECK(face.zone == "Asia/Tokyo");
    CHECK(face.utcMs == Winter().toMSecsSinceEpoch());
}

TEST_CASE("A callsign gives the time where the station is", "[worldclock]") {
    const auto japan = FindContactTime("JA1ABC", "20M", {}, Winter());
    REQUIRE(japan);
    CHECK(japan->zone == "Asia/Tokyo");
    CHECK(ContactTimeLine(*japan, Winter()).contains("21:00"));

    const auto usa = FindContactTime("K1ABC", "20M", {}, Winter());   // too wide to guess: a range
    REQUIRE(usa);
    CHECK(usa->zone.isEmpty());
    CHECK(usa->earliestOffset < usa->latestOffset);
    CHECK(ContactTimeLine(*usa, Winter()).contains("exact place unknown"));

    const auto boston = FindContactTime("K1ABC", "20M", "FN42", Winter());   // a locator settles it
    REQUIRE(boston);
    REQUIRE_FALSE(boston->zone.isEmpty());
    CHECK(QTimeZone(boston->zone).offsetFromUtc(Winter()) == -5 * 3600);
}

TEST_CASE("The contact clock follows the last station noted", "[worldclock]") {
    SetLastContact("JA1ABC", "20M");
    const auto last = LastContactTime(Winter());
    REQUIRE(last);
    CHECK(last->call == "JA1ABC");
    SetLastContact({}, {});
    CHECK_FALSE(LastContactTime(Winter()));
}

TEST_CASE("The contact clock goes on flashing when a station is picked, then settles", "[worldclock]") {
    FlashLastContact();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    CHECK(ContactFlash(now) > 0.9);
    CHECK(ContactFlash(now + kContactPulseMs / 2) < 0.6);
    CHECK(ContactFlash(now + 8 * kContactPulseMs) > 0.9);   // still flashing
    CHECK(ContactFlash(now + kContactFlashMs) == 0.0);
}

TEST_CASE("A CB call sign is only placed when the band is given", "[worldclock]") {
    CHECK_FALSE(FindContactTime("26AT101", {}, {}, Winter()));
    CHECK(FindContactTime("26AT101", "11M", {}, Winter()));
}

TEST_CASE("Island territories keep their own time, not the parent country's", "[worldclock]") {
    const auto offset = [](const char* call, const char* grid = "") {
        const auto found = FindContactTime(call, "20M", grid, Winter());
        REQUIRE(found);
        REQUIRE_FALSE(found->zone.isEmpty());
        return QTimeZone(found->zone).offsetFromUtc(Winter());
    };
    CHECK(offset("KP4ABC") == -4 * 3600);            // Puerto Rico, not New York
    CHECK(offset("KP4ABC", "FK68") == -4 * 3600);    // a locator does not move it back
    CHECK(offset("KP2ABC") == -4 * 3600);            // US Virgin Islands
    CHECK(offset("KH8ABC") == -11 * 3600);           // American Samoa
}

TEST_CASE("The contact clock says when a time is an estimate", "[worldclock]") {
    ContactTime contact;
    contact.call = "VK2ABC";
    CHECK(ContactClockName(contact) == "VK2ABC");
    contact.approximate = true;
    CHECK(ContactClockName(contact) == "VK2ABC approx.");
}

TEST_CASE("A grid square stays with the station it was entered for", "[worldclock]") {
    CHECK(GridBelongsTo("", "JA1ABC"));           // entered before the call
    CHECK(GridBelongsTo("JA1", "JA1ABC"));        // still typing the call
    CHECK(GridBelongsTo("G3ABC", "G3ABC/P"));
    CHECK_FALSE(GridBelongsTo("K1ABC", "JA1ABC"));
    CHECK_FALSE(GridBelongsTo("-", "JA1ABC"));
}

TEST_CASE("Add a place lists zones by country", "[worldclock]") {
    const auto choices = ZoneChoices();
    const auto has = [&](const char* country, const char* zone) {
        for (const ZoneChoice& c : choices)
            if (c.zone == zone) return c.label.startsWith(QString::fromLatin1(country) + ": ");
        return false;
    };
    CHECK(has("Japan", "Asia/Tokyo"));
    CHECK(has("United Arab Emirates", "Asia/Dubai"));
    CHECK(has("South Africa", "Africa/Johannesburg"));
    CHECK(has("New Zealand", "Pacific/Auckland"));
}

TEST_CASE("Sunrise and sunset at the contact", "[worldclock]") {
    const SunNews tokyo = SunAt(35.7, 139.7, Winter());   // 21:00 there: night, sunrise in about ten hours
    CHECK_FALSE(tokyo.upNow);
    REQUIRE(tokyo.next.isValid());
    CHECK(Winter().secsTo(tokyo.next) / 3600 == 9);
    CHECK_FALSE(tokyo.greyline);
    CHECK(SunAt(35.7, 139.7, tokyo.next.addSecs(20 * 60)).greyline);
    CHECK_FALSE(SunAt(80.0, 0.0, Winter()).next.isValid());   // polar night
    const auto japan = FindContactTime("JA1ABC", "20M", {}, Winter());
    REQUIRE(japan);
    CHECK(ContactTimeLine(*japan, Winter()).contains("Sunrise at 06:"));
    CHECK(ShortContactTime("JA1ABC", "20M", Winter()) == "21:00");
    CHECK(ShortContactTime("K1ABC", "20M", Winter()).endsWith("h"));
}

TEST_CASE("The clock on the CT is found by the name it sends", "[worldclock]") {
    const std::vector<WorldPlace> places = {{"London", "Europe/London"}, {"Perth, WA", "Australia/Perth"}};
    SetCtWorldPlace("Perth  WA");
    CHECK(CtWorldPlaceIn(places) == 1);
    SetCtWorldPlace({});
    CHECK(CtWorldPlaceIn(places) == -1);
}

TEST_CASE("Day and night on a clock follow the sun", "[worldclock]") {
    const QDateTime evening(QDate(2026, 1, 15), QTime(16, 45), QTimeZone::UTC);   // London: dark, though before 6pm
    CHECK(ZonePosition("Europe/London").has_value());
    CHECK_FALSE(IsDayThere("Europe/London", evening));
    CHECK(IsDayThere("Europe/London", Winter()));
    CHECK(IsGreyline(51.5, -0.1, QDateTime(QDate(2026, 1, 15), QTime(16, 20), QTimeZone::UTC)));
    CHECK_FALSE(IsGreyline(51.5, -0.1, Winter()));
}

TEST_CASE("World clocks can be set out in rows or columns", "[worldclock]") {
    static int argc = 1; static char a0[] = "t"; static char* argv[] = {a0, nullptr};
    if (!QApplication::instance()) new QApplication(argc, argv);
    QCoreApplication::setOrganizationName("hl2-world-clock-test");
    QCoreApplication::setApplicationName("hl2-world-clock-test-1");
    QSettings().clear();
    hl2::gui::WorldClockWidget clocks;
    clocks.SetLookKey("test/clockLook");
    int refits = 0;
    clocks.layoutChanged = [&refits] { ++refits; };

    CHECK(clocks.Grid(6, 900, 300) == std::pair{3, 2});   // automatic: as large as they can be
    CHECK(clocks.HeightFor(900, 300) == 300);
    clocks.SetLayoutChoice(2);   // two columns
    CHECK(refits == 1);
    CHECK(clocks.Grid(5, 900, 300) == std::pair{2, 3});
    clocks.SetLayoutChoice(-1);   // one row
    CHECK(clocks.Grid(6, 900, 300) == std::pair{6, 1});
    clocks.SetLayoutChoice(8);
    CHECK(clocks.Grid(3, 900, 300) == std::pair{3, 1});   // no more columns than clocks

    // Remembered for this set of clocks only, and picked up by another showing the same.
    hl2::gui::WorldClockWidget again;
    again.SetLookKey("test/clockLook");
    CHECK(again.LayoutChoice() == 8);
    again.SetLookKey("test/otherClocks");
    CHECK(again.LayoutChoice() == 0);
    QSettings().clear();
}

TEST_CASE("The world clocks are drawn once a second, not at every look", "[worldclock]") {
    static int argc = 1; static char a0[] = "t"; static char* argv[] = {a0, nullptr};
    if (!QApplication::instance()) new QApplication(argc, argv);
    struct Counter : QObject {
        int paints = 0;
        bool eventFilter(QObject*, QEvent* event) override {
            paints += event->type() == QEvent::Paint;
            return false;
        }
    } counter;
    WorldClockWidget clocks;
    clocks.resize(400, 260);
    clocks.setAttribute(Qt::WA_DontShowOnScreen);   // other tests' windows must not make it repaint
    clocks.show();
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 700) QApplication::processEvents(QEventLoop::AllEvents, 20);   // past the first look
    clocks.installEventFilter(&counter);
    timer.restart();
    while (timer.elapsed() < 3000) QApplication::processEvents(QEventLoop::AllEvents, 20);
    CHECK(counter.paints >= 2);   // it does keep going
    CHECK(counter.paints <= 4);   // twice a second would be six
}

TEST_CASE("World clocks can be shown as a short digital list", "[worldclock]") {
    static int argc = 1; static char a0[] = "t"; static char* argv[] = {a0, nullptr};
    if (!QApplication::instance()) new QApplication(argc, argv);
    QCoreApplication::setOrganizationName("hl2-world-clock-test");
    QCoreApplication::setApplicationName("hl2-world-clock-test-2");
    QSettings().clear();
    SetLastContact({}, {});
    WorldClockWidget clocks;
    clocks.SetLookKey("test/clockList");
    clocks.resize(720, 480);
    int refits = 0;
    clocks.layoutChanged = [&refits] { ++refits; };

    clocks.SetList(true);
    CHECK(refits == 1);
    const int rows = static_cast<int>(LoadWorldPlaces().size());
    CHECK(clocks.height() == rows * WorldClockWidget::kRowHeight + 8);   // the window shrinks to fit
    CHECK(clocks.HeightFor(900, 600) == rows * WorldClockWidget::kRowHeight + 8);
    CHECK_FALSE(clocks.grab().isNull());

    WorldClockWidget again;   // remembered
    again.resize(720, 480);   // the two share what is saved, the clock faces' size included
    again.SetLookKey("test/clockList");
    CHECK(again.IsList());

    // Its own columns or rows; the round clocks keep theirs.
    clocks.SetLayoutChoice(2);
    CHECK(clocks.width() == 2 * WorldClockWidget::kColumnWidth + 12);
    CHECK(clocks.height() == (rows + 1) / 2 * WorldClockWidget::kRowHeight + 8);
    clocks.SetLayoutChoice(-2);
    CHECK(clocks.height() == 2 * WorldClockWidget::kRowHeight + 8);
    CHECK(clocks.Grid(rows, 900, 600) == std::pair{(rows + 1) / 2, 2});
    clocks.SetLayoutChoice(2);
    CHECK_FALSE(clocks.grab().isNull());

    clocks.SetList(false);
    CHECK(clocks.LayoutChoice() == 0);
    CHECK(clocks.size() == QSize(720, 480));
    QSettings().clear();
}

TEST_CASE("A digital list on a HUD keeps the HUD's size, and a window follows the list", "[worldclock]") {
    static int argc = 1; static char a0[] = "t"; static char* argv[] = {a0, nullptr};
    if (!QApplication::instance()) new QApplication(argc, argv);
    QCoreApplication::setOrganizationName("hl2-world-clock-test");
    QCoreApplication::setApplicationName("hl2-world-clock-test-3");
    QSettings().clear();
    SetLastContact({}, {});
    QWidget hud;
    WorldClockWidget child(&hud);
    child.setMinimumSize(40, 40);
    child.SetList(true);
    CHECK(child.minimumSize() == QSize(40, 40));
    child.SetList(false);

    WorldClockWidget window;   // same settings as the HUD: switched there, followed here
    window.resize(720, 480);
    child.SetList(true);
    window.SetLookKey("worldClock/look");
    const int rows = static_cast<int>(LoadWorldPlaces().size());
    CHECK(window.height() == rows * WorldClockWidget::kRowHeight + 8);

    auto places = LoadWorldPlaces();   // one more place: the window grows a row
    places.push_back({"Delhi", "Asia/Kolkata"});
    SaveWorldPlaces(places);
    QElapsedTimer waited;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.show();
    waited.start();
    while (waited.elapsed() < 2600) QApplication::processEvents(QEventLoop::AllEvents, 20);
    CHECK(window.height() == (rows + 1) * WorldClockWidget::kRowHeight + 8);
    QSettings().clear();
}

