// Dragging the waterfall to slide its level range (2026-11-26).
#include <QPainter>
#include <QApplication>
#include <QImage>
#include <QMouseEvent>
#include <catch2/catch_test_macros.hpp>

#include "scale_drag.hpp"
#include "waterfall_3d_decor.hpp"
#include "waterfall_widget.hpp"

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
void Mouse(QWidget& widget, QEvent::Type type, QPoint at, Qt::MouseButton button, Qt::MouseButtons held) {
    QMouseEvent event(type, at, widget.mapToGlobal(at), button, held, Qt::NoModifier);
    QCoreApplication::sendEvent(&widget, &event);
}
}  // namespace

TEST_CASE("A level drag keeps the size of the range, follows the mouse and stops at the limits", "[scaledrag]") {
    const auto down = SlideDbRange(-125.0f, -25.0f, 40, 400);   // 100 dB over 400 pixels: 40 pixels are 10 dB
    CHECK(down.first == -115.0f);
    CHECK(down.second == -15.0f);
    const auto up = SlideDbRange(-125.0f, -25.0f, -40, 400);
    CHECK(up.first == -135.0f);
    CHECK(up.second == -35.0f);
    const auto top = SlideDbRange(-125.0f, -25.0f, 100000, 400);
    CHECK(top.second == 40.0f);
    CHECK(top.second - top.first == 100.0f);
    const auto bottom = SlideDbRange(-125.0f, -25.0f, -100000, 400);
    CHECK(bottom.first == -200.0f);
    CHECK_FALSE(StartsScaleDrag(0, 4));
    CHECK_FALSE(StartsScaleDrag(20, 8));   // mostly sideways
    CHECK(StartsScaleDrag(2, -6));
}

TEST_CASE("Dragging the waterfall up or down reports the drag, and a click or a sideways move does not", "[scaledrag]") {
    EnsureApp();
    WaterfallWidget waterfall;
    waterfall.resize(400, 200);
    std::vector<std::pair<int, bool>> seen;
    QObject::connect(&waterfall, &WaterfallWidget::ScaleDragged, &waterfall, [&seen](int dy, bool begin) { seen.emplace_back(dy, begin); });
    Mouse(waterfall, QEvent::MouseButtonPress, {100, 50}, Qt::LeftButton, Qt::LeftButton);
    Mouse(waterfall, QEvent::MouseButtonRelease, {100, 50}, Qt::LeftButton, Qt::NoButton);
    Mouse(waterfall, QEvent::MouseButtonPress, {100, 50}, Qt::LeftButton, Qt::LeftButton);
    Mouse(waterfall, QEvent::MouseMove, {160, 56}, Qt::NoButton, Qt::LeftButton);
    Mouse(waterfall, QEvent::MouseButtonRelease, {160, 56}, Qt::LeftButton, Qt::NoButton);
    CHECK(seen.empty());
    Mouse(waterfall, QEvent::MouseButtonPress, {100, 50}, Qt::LeftButton, Qt::LeftButton);
    Mouse(waterfall, QEvent::MouseMove, {101, 80}, Qt::NoButton, Qt::LeftButton);
    Mouse(waterfall, QEvent::MouseMove, {101, 30}, Qt::NoButton, Qt::LeftButton);
    Mouse(waterfall, QEvent::MouseButtonRelease, {101, 30}, Qt::LeftButton, Qt::NoButton);
    REQUIRE(seen.size() == 3);
    CHECK(seen[0] == std::pair<int, bool>{0, true});
    CHECK(seen[1] == std::pair<int, bool>{30, false});
    CHECK(seen[2] == std::pair<int, bool>{-20, false});
}

TEST_CASE("A new range recolours the whole of the 3D waterfall's history, newest row first", "[waterfall3d]") {
    Waterfall3DHistory history(4, 3);
    Waterfall3DHistory::Palette palette{};
    for (size_t i = 0; i < palette.size(); ++i) palette[i] = {static_cast<std::uint8_t>(i), 0, 0};
    const auto red = [](const std::vector<std::uint8_t>& pixels, int row) { return static_cast<int>(pixels[static_cast<size_t>(row) * 4 * 4]); };
    CHECK(history.Empty());
    history.Push({-100.0f, -100.0f, -100.0f, -100.0f});
    history.Push({-80.0f, -80.0f, -80.0f, -80.0f});
    CHECK_FALSE(history.Empty());
    const auto wide = history.Pixels(-130.0f, -80.0f, palette);
    CHECK(red(wide, 0) == 255);
    CHECK(red(wide, 1) == 153);
    CHECK(red(wide, 2) == 0);   // never filled: the quietest colour
    const auto raised = history.Pixels(-100.0f, -60.0f, palette);
    CHECK(red(raised, 0) == 128);
    CHECK(red(raised, 1) == 0);
    for (int i = 0; i < 3; ++i) history.Push({-90.0f, -90.0f, -90.0f, -90.0f});   // round the ring: the oldest rows are gone
    const auto wrapped = history.Pixels(-130.0f, -80.0f, palette);
    CHECK(red(wrapped, 0) == 204);
    CHECK(red(wrapped, 2) == 204);
}

TEST_CASE("A 3D waterfall view takes the level drag", "[waterfall3d]") {
    EnsureApp();
    for (const auto camera : {Waterfall3DCamera::Angled, Waterfall3DCamera::Raised, Waterfall3DCamera::Overhead}) {
        const double top = Waterfall3DFarEdgeTop(camera, 4.0);
        CHECK(top >= 0.0);
        CHECK(top < 0.6);
    }
    QWidget view;
    view.resize(400, 200);
    std::vector<std::pair<int, bool>> seen;
    new Waterfall3DDecor(&view, [&seen](int dy, bool begin) { seen.emplace_back(dy, begin); });
    Mouse(view, QEvent::MouseButtonPress, {100, 50}, Qt::LeftButton, Qt::LeftButton);
    Mouse(view, QEvent::MouseButtonRelease, {100, 50}, Qt::LeftButton, Qt::NoButton);
    CHECK(seen.empty());
    Mouse(view, QEvent::MouseButtonPress, {100, 50}, Qt::LeftButton, Qt::LeftButton);
    Mouse(view, QEvent::MouseMove, {102, 90}, Qt::NoButton, Qt::LeftButton);
    Mouse(view, QEvent::MouseButtonRelease, {102, 90}, Qt::LeftButton, Qt::NoButton);
    REQUIRE(seen.size() == 2);
    CHECK(seen[0] == std::pair<int, bool>{0, true});
    CHECK(seen[1] == std::pair<int, bool>{40, false});
}
