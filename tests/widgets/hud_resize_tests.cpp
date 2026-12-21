// The HUD's corner grip (2026-11-29): the scaling it works out, and what its mouse presses report.
#include <vector>

#include <QApplication>
#include <QMainWindow>
#include <QVBoxLayout>
#include <QMouseEvent>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "hud_resize.hpp"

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

void Send(QWidget& w, QEvent::Type type, QPoint global, Qt::MouseButton button = Qt::LeftButton) {
    const Qt::MouseButtons held = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::MouseButtons(button);
    QMouseEvent event(type, QPointF(5, 5), QPointF(global), button, held, Qt::NoModifier);
    QCoreApplication::sendEvent(&w, &event);
}

const QSize kRoom(2560, 1400);
}  // namespace

TEST_CASE("Dragging a HUD's grip scales its Size and Width together", "[hudresize]") {
    const HudScale start{100, 280, 1.0};
    const QSize px(280, 200);

    const HudScale still = ScaledHud(start, px, {0, 0}, kRoom);
    CHECK(still.sizePercent == 100);
    CHECK(still.widthPx == 280);

    const HudScale twice = ScaledHud(start, px, {280, 200}, kRoom);   // along the diagonal by its own length
    CHECK(twice.sizePercent == 200);
    CHECK(twice.widthPx == 560);
    CHECK(twice.factor == Catch::Approx(2.0));

    const HudScale smaller = ScaledHud(start, px, {-70, -50}, kRoom);
    CHECK(smaller.sizePercent == 75);
    CHECK(smaller.widthPx == 210);

    const HudScale sideways = ScaledHud(start, px, {100, 0}, kRoom);   // one direction alone still works
    CHECK(sideways.sizePercent > 100);
    CHECK(sideways.widthPx > 280);
}

TEST_CASE("A HUD's grip stops at the limits and at the edge of the screen", "[hudresize]") {
    const HudScale shrunk = ScaledHud({100, 280, 1.0}, {280, 200}, {-5000, -5000}, kRoom);
    CHECK(shrunk.sizePercent == kHudMinSizePercent);   // 50 % of 280 px is the 140 px minimum too
    CHECK(shrunk.widthPx == kHudMinWidthPx);

    const HudScale narrow = ScaledHud({100, 160, 1.0}, {160, 100}, {-5000, -5000}, kRoom);
    CHECK(narrow.widthPx == kHudMinWidthPx);           // the width limit comes first, and Size keeps in proportion
    CHECK(narrow.sizePercent == 88);

    const HudScale tall = ScaledHud({100, 280, 1.0}, {280, 700}, {5000, 5000}, kRoom);
    CHECK(tall.factor == Catch::Approx(2.0));          // 1400 px of room for a 700 px HUD
    CHECK(tall.sizePercent == 200);

    const HudScale wide = ScaledHud({100, 700, 1.0}, {700, 100}, {50000, 0}, {100000, 100000});
    CHECK(wide.sizePercent == kHudMaxSizePercent);
    CHECK(wide.widthPx == 2800);

    const HudScale tooBig = ScaledHud({100, 280, 1.0}, {280, 1600}, {100, 600}, kRoom);   // already taller than the screen
    CHECK(tooBig.factor == Catch::Approx(1.0));
    CHECK(ScaledHud({100, 280, 1.0}, {280, 1600}, {-100, -600}, kRoom).factor < 1.0);
}

TEST_CASE("The grip reports a drag from where it was pressed, and a double-click resets without resizing", "[hudresize]") {
    EnsureApp();
    int pressed = 0, resets = 0;
    std::vector<QPoint> drags;
    std::vector<bool> releases;
    HudResizeGrip grip({[&] { ++pressed; }, [&](QPoint d) { drags.push_back(d); }, [&](bool moved) { releases.push_back(moved); }, [&] { ++resets; }}, nullptr);

    Send(grip, QEvent::MouseButtonPress, {500, 500});
    CHECK(grip.Dragging());
    Send(grip, QEvent::MouseMove, {501, 500});   // a jitter is not a drag
    CHECK(drags.empty());
    Send(grip, QEvent::MouseMove, {540, 530});
    Send(grip, QEvent::MouseMove, {501, 500});   // back near the start still reports, once dragging
    Send(grip, QEvent::MouseButtonRelease, {501, 500});
    CHECK(pressed == 1);
    CHECK(drags == std::vector<QPoint>{{40, 30}, {1, 0}});
    CHECK(releases == std::vector<bool>{true});
    CHECK_FALSE(grip.Dragging());

    releases.clear();
    drags.clear();
    Send(grip, QEvent::MouseButtonPress, {500, 500});
    Send(grip, QEvent::MouseButtonRelease, {500, 500});
    Send(grip, QEvent::MouseButtonDblClick, {500, 500});
    Send(grip, QEvent::MouseButtonRelease, {500, 500});
    CHECK(resets == 1);
    CHECK(drags.empty());
    CHECK(releases == std::vector<bool>{false});

    releases.clear();
    Send(grip, QEvent::MouseButtonPress, {500, 500});
    Send(grip, QEvent::MouseMove, {560, 560});
    grip.Finish();   // hidden under the mouse
    grip.Finish();
    CHECK(releases == std::vector<bool>{true});

    Send(grip, QEvent::MouseButtonPress, {500, 500}, Qt::RightButton);
    CHECK_FALSE(grip.Dragging());
}

// A HUD works out its height straight after its items have been restyled (2026-12-14, gaps left after dragging the grip).
TEST_CASE("A HUD's height is right as soon as an item inside it has shrunk", "[hudresize]") {
    EnsureApp();
    QMainWindow hud;
    auto* content = new QWidget(&hud);
    auto* column = new QVBoxLayout(content);
    column->setContentsMargins(0, 0, 0, 0);
    auto* item = new QWidget(content);   // as a HUD's item: a box of its own round the view
    auto* inner = new QVBoxLayout(item);
    inner->setContentsMargins(0, 0, 0, 0);
    auto* view = new QWidget(item);
    view->setFixedHeight(400);
    inner->addWidget(view);
    column->addWidget(item);
    hud.setCentralWidget(content);
    hud.show();
    QCoreApplication::processEvents();
    REQUIRE(hud.sizeHint().height() == 400);

    view->setFixedHeight(100);
    content->layout()->activate();
    hud.layout()->activate();
    WARN("height without the inner layouts: " << hud.sizeHint().height());
    ActivateHudLayouts(content);
    hud.layout()->activate();
    CHECK(hud.sizeHint().height() == 100);
}
