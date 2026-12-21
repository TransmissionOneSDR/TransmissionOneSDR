// AGC lines over the spectrum (2026-11-29): the line is drawn at the right height, only the tag takes the mouse, a drag is
// reported in dB, and Auto AGC makes it undraggable.
#include <cmath>

#include <QApplication>
#include <QMouseEvent>
#include <QStackedWidget>
#include <catch2/catch_test_macros.hpp>

#include "agc_lines_overlay.hpp"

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

void Send(QWidget* widget, QEvent::Type type, double globalY) {
    const Qt::MouseButtons held = type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton;
    QMouseEvent event(type, QPointF(5, 5), QPointF(100, globalY), Qt::LeftButton, held, Qt::NoModifier);
    QCoreApplication::sendEvent(widget, &event);
}
}  // namespace

TEST_CASE("AGC line height follows the spectrum's dB scale", "[agclines]") {
    CHECK(AgcLineY(-25.0, -125.0, -25.0, 0, 101) == 0);
    CHECK(AgcLineY(-125.0, -125.0, -25.0, 0, 101) == 100);
    CHECK(AgcLineY(-75.0, -125.0, -25.0, 0, 101) == 50);
    CHECK(AgcLineY(0.0, -125.0, -25.0, 0, 101) == 0);       // off the top: held at the edge
    CHECK(AgcLineY(-200.0, -125.0, -25.0, 0, 101) == 100);
}

TEST_CASE("AGC lines overlay: drawn, dragged by its tag only, not draggable under Auto AGC", "[agclines]") {
    EnsureApp();
    QStackedWidget stack;
    stack.addWidget(new QWidget);
    stack.resize(600, 132);   // 101 pixels of trace above the 31 pixel ruler
    auto* overlay = new AgcLinesOverlay(&stack);
    double dragged = 0.0;
    int starts = 0;
    overlay->onDragStart = [&] { ++starts; };
    overlay->onDrag = [&](double db) { dragged = db; };
    stack.show();
    QCoreApplication::processEvents();

    AgcLinesState state;
    state.show = true;
    state.kneeDb = -75.0;
    overlay->Feed(state, -125.0f, -25.0f);
    auto* handle = stack.findChild<QWidget*>("agcDragHandle");
    REQUIRE(handle);
    CHECK_FALSE(overlay->isHidden());
    CHECK_FALSE(handle->isHidden());
    CHECK(overlay->testAttribute(Qt::WA_TransparentForMouseEvents));
    CHECK_FALSE(handle->testAttribute(Qt::WA_TransparentForMouseEvents));
    CHECK(std::abs(handle->geometry().center().y() - 50) <= 1);
    CHECK(handle->geometry().right() <= stack.width());

    const QImage picture = overlay->grab().toImage();
    // The picture is in screen pixels: larger than the widget when the screen is scaled (125 % and so on).
    const double scale = picture.devicePixelRatio();
    const int middle = static_cast<int>(std::lround(50.0 * scale));
    int drawn = 0;
    for (int y = middle - 2; y <= middle + 2; ++y) {
        int onRow = 0;
        for (int x = 0; x < static_cast<int>(300 * scale); ++x) onRow += picture.pixelColor(x, y).green() > 120 ? 1 : 0;
        drawn = std::max(drawn, onRow);
    }
    CHECK(drawn > 50);   // a dashed line along the knee's height

    Send(handle, QEvent::MouseButtonPress, 200.0);
    Send(handle, QEvent::MouseMove, 180.0);   // 20 pixels up of 100 dB over 100 pixels
    CHECK(starts == 1);
    CHECK(std::abs(dragged - 20.0) < 0.01);
    Send(handle, QEvent::MouseButtonRelease, 180.0);
    Send(handle, QEvent::MouseMove, 100.0);
    CHECK(std::abs(dragged - 20.0) < 0.01);   // let go: no more

    state.automatic = true;
    overlay->Feed(state, -125.0f, -25.0f);
    Send(handle, QEvent::MouseButtonPress, 200.0);
    Send(handle, QEvent::MouseMove, 150.0);
    CHECK(starts == 1);
    CHECK(std::abs(dragged - 20.0) < 0.01);
    CHECK(handle->toolTip().contains("cannot be dragged"));

    stack.addWidget(new QWidget);
    stack.setCurrentIndex(1);   // another renderer comes to the front: the lines stay above it
    CHECK(stack.children().indexOf(overlay) > stack.children().indexOf(stack.widget(1)));

    overlay->Feed({}, -125.0f, -25.0f);
    CHECK(overlay->isHidden());
    CHECK(handle->isHidden());
}
