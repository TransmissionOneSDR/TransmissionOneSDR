// A double-click on a slice mutes it, and another brings it back.
#include <QApplication>
#include <QGroupBox>
#include <QMouseEvent>
#include <QPushButton>
#include <QSettings>
#include <catch2/catch_test_macros.hpp>

#include "slices_window.hpp"

using namespace hl2::gui;

TEST_CASE("Double-clicking a slice mutes and unmutes it", "[slices]") {
    static int argc = 1;
    static char name[] = "hl2_widget_tests";
    static char* argv[] = {name};
    if (!QApplication::instance()) new QApplication(argc, argv);
    QCoreApplication::setOrganizationName("hl2-slice-mute-test");
    QCoreApplication::setApplicationName("hl2-slice-mute-test");
    QSettings().clear();

    SlicesWindow window;
    std::array<SliceState, kSliceCount> states{};
    states[0].enabled = true;
    states[0].frequencyHz = 14'200'000.0;
    int edits = 0;
    QObject::connect(&window, &SlicesWindow::StateEdited, &window, [&](int index, const SliceState& state) {
        ++edits;
        states[static_cast<size_t>(index)] = state;
        window.SetStates(states, 14'200'000.0, 90'000.0, 0);
    });
    window.SetStates(states, 14'200'000.0, 90'000.0, 0);

    QGroupBox* box = nullptr;
    for (QGroupBox* b : window.findChildren<QGroupBox*>())
        if (b->title() == "Slice A") box = b;
    REQUIRE(box);
    const auto doubleClick = [box] {
        QMouseEvent event(QEvent::MouseButtonDblClick, QPointF(5, 5), box->mapToGlobal(QPointF(5, 5)), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(box, &event);
    };
    doubleClick();
    CHECK(states[0].muted);
    CHECK(states[0].volumePercent == 100);   // kept for unmuting
    doubleClick();
    CHECK_FALSE(states[0].muted);
    CHECK(edits == 2);

    // Jumping: one slice alone, then the next, then all of them.
    states[1] = states[0];
    window.SetStates(states, 14'200'000.0, 90'000.0, 0);
    const auto press = [&window](const QString& text) {
        for (QPushButton* b : window.findChildren<QPushButton*>())
            if (b->text() == text) b->click();
    };
    press("B");
    CHECK(states[0].muted);
    CHECK_FALSE(states[1].muted);
    press("A");
    CHECK_FALSE(states[0].muted);
    CHECK(states[1].muted);
    press("C");   // switched off: nothing changes
    CHECK(states[1].muted);
    press("All");
    CHECK_FALSE(states[0].muted);
    CHECK_FALSE(states[1].muted);
    QSettings().clear();
}
