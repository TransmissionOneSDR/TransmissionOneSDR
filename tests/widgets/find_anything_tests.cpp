// Find anything (2026-11-29): which entries match and in what order, which menu entries are offered (never a switch or an
// entry that acts at once), and the box itself: it opens the picked entry once, after closing.
#include <QApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMenuBar>
#include <QPointer>
#include <catch2/catch_test_macros.hpp>

#include "find_anything.hpp"
#include "view_menu_layout.hpp"

using namespace hl2::gui;

namespace {
void EnsureApp() {
    if (!QCoreApplication::instance()) {
        static int argc = 1;
        static char arg0[] = "hl2_widget_tests";
        static char* argv[] = {arg0, nullptr};
        static QApplication app(argc, argv);
    }
}

std::vector<FindEntry> Sample() {
    return {{"Logbook", "View", FindKind::Window, {}},
            {"Antenna Switch", "Settings > Devices > External Devices", FindKind::SettingsSection, {}},
            {"Noise Reduction (NR2)", "Settings > Receive > RX", FindKind::Setting, {}},
            {"Rotator", "Settings > Devices > External Devices", FindKind::SettingsSection, {}},
            {"Show rotator panel", "Settings > Devices > External Devices > Rotator", FindKind::Setting, {}},
            {"Noise", "Settings > Receive > RX", FindKind::SettingsSection, {}}};
}

QStringList Titles(const std::vector<FindEntry>& entries, const QString& query) {
    QStringList titles;
    for (const int i : RankFindEntries(entries, query)) titles << entries[static_cast<std::size_t>(i)].title;
    return titles;
}
}  // namespace

TEST_CASE("Find anything ranks an exact name first, then names that start with it, then places", "[find]") {
    const auto entries = Sample();
    CHECK(Titles(entries, "rotator") == QStringList{"Rotator", "Show rotator panel"});
    CHECK(Titles(entries, "ROT").first() == "Rotator");
    CHECK(Titles(entries, "noise").first() == "Noise");
    CHECK(Titles(entries, "noise nr2") == QStringList{"Noise Reduction (NR2)"});
    CHECK(Titles(entries, "devices rotator").contains("Rotator"));        // the place helps
    CHECK(Titles(entries, "logbook") == QStringList{"Logbook"});
    CHECK(Titles(entries, "zebra").isEmpty());
    CHECK(Titles(entries, "devices").isEmpty());                          // only a place: not a match
    CHECK_FALSE(Titles(entries, "rotator").contains("Antenna Switch"));
    CHECK(Titles(entries, "  ") == QStringList{"Logbook"});               // nothing typed: the windows
    CHECK(RankFindEntries(entries, "s", 2).size() == 2);
}

TEST_CASE("Find anything offers only menu entries that open something", "[find]") {
    EnsureApp();
    QMenuBar bar;
    QMenu* file = bar.addMenu("File");
    file->addAction("Export Settings...");
    file->addAction("Tune to next needed spot");
    QMenu* view = bar.addMenu("View");
    for (const char* name : {"Logbook", "Voice Keyer", "Zero beat RX1 (CW)", "Undo HUD Change", "Announce frequency and signal"}) view->addAction(name);
    view->addAction("Hide All HUDs")->setCheckable(true);
    view->addAction("YouTube Chat")->setVisible(false);
    QMenu* replay = view->addMenu("Instant Replay");
    replay->addAction("Replay last 10 seconds");
    ArrangeViewMenu(view);
    QMenu* help = bar.addMenu("Help");
    help->addAction("About");
    help->addAction("Show tooltips")->setCheckable(true);
    help->addAction("Find anything...")->setObjectName("findAnythingAction");
    bar.addMenu("Presets")->addAction("Contest");

    QStringList offered;
    for (const FindEntry& entry : MenuFindEntries(&bar)) offered << entry.where + ": " + entry.title;
    offered.sort();
    CHECK(offered == QStringList{"File: Export Settings", "Help: About", "View > Audio and Voice: Voice Keyer", "View: Logbook"});
}

TEST_CASE("Find anything box: type, move with the arrows, Enter opens that one once and closes", "[find]") {
    EnsureApp();
    QStringList opened;
    std::vector<FindEntry> entries = Sample();
    for (FindEntry& entry : entries) entry.open = [&opened, title = entry.title] { opened << title; };
    QWidget owner;
    QPointer<FindAnythingDialog> box = new FindAnythingDialog(entries, &owner);
    box->show();
    auto* edit = box->findChild<QLineEdit*>();
    auto* list = box->findChild<QListWidget*>();
    REQUIRE(edit);
    REQUIRE(list);
    edit->setText("rotator");
    CHECK(list->count() == 2);
    CHECK(list->currentRow() == 0);
    QKeyEvent down(QEvent::KeyPress, Qt::Key_Down, Qt::NoModifier);
    QCoreApplication::sendEvent(edit, &down);
    CHECK(list->currentRow() == 1);
    emit edit->returnPressed();
    emit list->itemActivated(list->currentItem());   // a second signal for the same choice
    CHECK(opened.isEmpty());                          // not until the box has closed
    QCoreApplication::processEvents();
    CHECK(opened == QStringList{"Show rotator panel"});
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    CHECK(box.isNull());
}
