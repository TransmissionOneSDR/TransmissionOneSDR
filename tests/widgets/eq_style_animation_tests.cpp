// Animated graphic EQ (2026-11-26, "the EQ HUDs stay static"): the Settings page and the HUDs share one "measure the band levels" switch.
// A view that is hidden switches it off; a view that is on screen must keep it on and keep reading the live levels.
#include <vector>

#include <QApplication>
#include <QDoubleSpinBox>
#include <QMouseEvent>
#include <QElapsedTimer>
#include <catch2/catch_test_macros.hpp>

#include "eq_style_widget.hpp"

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
void RunFor(int ms) {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
}
}  // namespace

TEST_CASE("A graphic EQ on screen keeps its live levels on when another view of it is hidden", "[eqanim]") {
    EnsureApp();
    bool measuring = false;
    int reads = 0;
    const auto levels = [&reads] {
        ++reads;
        return std::vector<double>(10, -40.0);
    };

    EqStyleWidget hud;   // as a HUD binds it: it only ever switches the measuring on
    hud.SetLevelSource(levels, [&measuring](bool on) { if (on) measuring = true; });
    hud.SetAnimate(true);
    hud.resize(300, 150);
    hud.show();
    RunFor(150);
    CHECK(measuring);
    CHECK(reads > 0);

    EqStyleWidget settingsPage;   // the Settings view, not showing: it switches the measuring off
    settingsPage.SetLevelSource(levels, [&measuring](bool on) { measuring = on; });
    settingsPage.SetAnimate(true);
    CHECK_FALSE(measuring);

    RunFor(150);
    CHECK(measuring);   // the HUD on screen has switched it on again
    hud.hide();
}

TEST_CASE("LED columns: the column that is pressed takes the gain under the pointer", "[eqlooks]") {
    EnsureApp();
    std::vector<QDoubleSpinBox> boxes(10);
    std::vector<QDoubleSpinBox*> spins;
    for (size_t i = 0; i < boxes.size(); ++i) {
        boxes[i].setRange(-12.0, 12.0);
        boxes[i].setValue(static_cast<double>(i) * 2.0 - 9.0);
        spins.push_back(&boxes[i]);
    }
    EqStyleWidget view;
    view.SetFrequencies({32, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000});
    view.SetSpins(spins);
    view.SetStyle(EqStyleWidget::Style::LedColumns);
    view.resize(640, 320);
    CHECK(QString(EqStyleWidget::StyleName(EqStyleWidget::Style::LedColumns)) == "LED columns");
    const auto press = [&view](double x, double y) {
        QMouseEvent event(QEvent::MouseButtonPress, QPointF(x, y), QPointF(x, y), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&view, &event);
        QMouseEvent release(QEvent::MouseButtonRelease, QPointF(x, y), QPointF(x, y), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(&view, &release);
    };
    press(40.0, 10.0);   // the head of the first column
    CHECK(boxes[0].value() == 12.0);
    press(40.0, 278.0);   // its foot
    CHECK(boxes[0].value() == -12.0);
    press(600.0, 144.0);   // half way up the last
    CHECK(boxes[9].value() == 0.0);
    if (const QString folder = qEnvironmentVariable("HL2_SNAPSHOT"); !folder.isEmpty()) {
        for (size_t i = 0; i < boxes.size(); ++i) boxes[i].setValue(static_cast<double>(i) * 2.0 - 9.0);
        view.grab().save(folder + "/eq_columns.png");
        view.SetGradientFills(true);
        view.resize(460, 220);
        view.grab().save(folder + "/eq_columns_small.png");
    }
}

TEST_CASE("LED columns: while animating, the columns light with the live level", "[eqlooks]") {
    EnsureApp();
    std::vector<QDoubleSpinBox> boxes(10);
    std::vector<QDoubleSpinBox*> spins;
    for (auto& box : boxes) {
        box.setRange(-12.0, 12.0);
        box.setValue(0.0);
        spins.push_back(&box);
    }
    double level = -100.0;
    EqStyleWidget view;
    view.SetFrequencies({32, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000});
    view.SetSpins(spins);
    view.SetStyle(EqStyleWidget::Style::LedColumns);
    view.SetLevelSource([&level] { return std::vector<double>(10, level); }, [](bool) {});
    view.SetAnimate(true);
    view.resize(640, 320);
    view.show();
    RunFor(150);
    const QImage quiet = view.grab().toImage();
    level = -30.0;
    RunFor(150);
    const QImage loud = view.grab().toImage();
    // Near the head of the first column, above the 0 dB gain: dark when quiet, lit when the band is loud.
    int brighter = 0;
    for (int y = 40; y < 80; ++y) brighter += loud.pixelColor(40, y).value() > quiet.pixelColor(40, y).value() + 60 ? 1 : 0;
    CHECK(brighter > 10);
    if (const QString folder = qEnvironmentVariable("HL2_SNAPSHOT"); !folder.isEmpty()) {
        double band = 0;
        view.SetLevelSource([&band] {
            std::vector<double> levels;
            for (int i = 0; i < 10; ++i) levels.push_back(-75.0 + 40.0 * (i % 4) / 3.0);
            return levels;
        }, [](bool) {});
        for (size_t i = 0; i < boxes.size(); ++i) boxes[i].setValue(static_cast<double>(i) * 2.0 - 9.0);
        RunFor(600);
        view.grab().save(folder + "/eq_columns_live.png");
    }
    view.hide();
}

TEST_CASE("LED columns: gains that only go up run from zero at the foot", "[eqlooks]") {
    EnsureApp();
    std::vector<QDoubleSpinBox> boxes(10);
    std::vector<QDoubleSpinBox*> spins;
    for (size_t i = 0; i < boxes.size(); ++i) {
        boxes[i].setRange(0.0, 40.0);   // as the CFC compression
        boxes[i].setValue(static_cast<double>(i));
        spins.push_back(&boxes[i]);
    }
    EqStyleWidget view;
    view.SetFrequencies({32, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000});
    view.SetSpins(spins);
    view.SetStyle(EqStyleWidget::Style::LedColumns);
    view.resize(640, 320);
    const auto press = [&view](double y) {
        QMouseEvent event(QEvent::MouseButtonPress, QPointF(40.0, y), QPointF(40.0, y), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&view, &event);
        QMouseEvent release(QEvent::MouseButtonRelease, QPointF(40.0, y), QPointF(40.0, y), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(&view, &release);
    };
    press(10.0);   // the head of the first column
    CHECK(boxes[0].value() == 12.0);
    press(144.0);   // half way up
    CHECK(boxes[0].value() == 6.0);
    press(278.0);   // the foot
    CHECK(boxes[0].value() == 0.0);
    view.SetFullScale(true);   // as the CFC window: the whole range can be clicked
    press(10.0);
    CHECK(boxes[0].value() == 40.0);
    press(144.0);
    CHECK(boxes[0].value() == 20.0);
    press(278.0);
    CHECK(boxes[0].value() == 0.0);
    if (const QString folder = qEnvironmentVariable("HL2_SNAPSHOT"); !folder.isEmpty()) view.grab().save(folder + "/eq_columns_onesided.png");
}

TEST_CASE("An animated EQ with nothing moving is not drawn again", "[eqanim]") {
    EnsureApp();
    double level = -40.0;
    struct Counter : QObject {
        int paints = 0;
        bool eventFilter(QObject*, QEvent* event) override {
            paints += event->type() == QEvent::Paint;
            return false;
        }
    } counter;
    EqStyleWidget eq;
    std::vector<QDoubleSpinBox> spins(10);
    std::vector<QDoubleSpinBox*> pointers;
    for (auto& spin : spins) pointers.push_back(&spin);
    eq.SetStyle(EqStyleWidget::Style::LedColumns);
    eq.SetSpins(pointers);
    eq.SetLevelSource([&level] { return std::vector<double>(10, level); }, [](bool) {});
    eq.SetAnimate(true);
    eq.resize(300, 150);
    eq.setAttribute(Qt::WA_DontShowOnScreen);   // other tests' windows must not make it repaint
    eq.show();
    RunFor(200);
    eq.installEventFilter(&counter);
    RunFor(300);
    CHECK(counter.paints == 0);
    level = -30.0;   // several segments more
    RunFor(200);
    CHECK(counter.paints == 1);
}
