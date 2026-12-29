#include <algorithm>
#include <cstdlib>

#include <QApplication>
#include <QElapsedTimer>
#include <QMenu>
#include <QMouseEvent>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <catch2/catch_test_macros.hpp>

#include "brushed_metal.hpp"
#include "eq_style_widget.hpp"
#include "hud_spot_layer.hpp"
#include "interface_panel.hpp"

TEST_CASE("Audio interface panel: knobs, lamps and both equalisers work the real controls", "[panel]") {
    static int argc = 1; static char a0[] = "t"; static char* argv[] = {a0, nullptr};
    if (!QApplication::instance()) new QApplication(argc, argv);
    using namespace hl2::gui;

    double values[4] = {0, 50, 30, 20};
    bool lamps[4] = {false, false, false, false};
    bool live = true;
    InterfacePanelHooks hooks;
    const char* names[] = {"Mic gain", "Drive", "Volume", "Phones"};
    for (int i = 0; i < 4; ++i) {
        PanelKnob k;
        k.label = names[i];
        k.suffix = "%";
        k.value = [&values, i] { return values[i]; };
        k.minimum = [] { return 0.0; };
        k.maximum = [] { return 100.0; };
        k.set = [&values, i](double v) { values[i] = v; };
        k.enabled = [&live] { return live; };
        hooks.knobs.push_back(k);
    }
    const char* switches[] = {"48V", "Mon", "48V", "Mon"};
    for (int i = 0; i < 4; ++i)
        hooks.switches.push_back({switches[i], [&lamps, i] { return lamps[i]; }, [&lamps, i] { lamps[i] = !lamps[i]; }, {},
                                  i % 2 ? QColor(53, 217, 107) : QColor(255, 74, 61)});
    std::vector<QSpinBox*> tx, rx;
    for (int i = 0; i < 10; ++i) {
        tx.push_back(new QSpinBox);
        rx.push_back(new QSpinBox);
        tx.back()->setRange(-20, 20);
        rx.back()->setRange(-20, 20);
    }
    std::vector<int> bound;
    hooks.bindEq = [&](EqStyleWidget* view, int kind) {
        bound.push_back(kind);
        view->SetFrequencies({32, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000});
        view->SetSpins(kind == 5 ? tx : rx);
    };

    int receiver = 1;
    hooks.receiver = [&receiver] { return receiver; };

    InterfacePanel panel(hooks);
    panel.resize(InterfacePanel::kWidth, InterfacePanel::kHeight);
    panel.show();
    const auto send = [](QWidget* to, QEvent::Type type, QPointF at, Qt::MouseButtons held) {
        QMouseEvent event(type, at, at, Qt::LeftButton, held, Qt::NoModifier);
        QApplication::sendEvent(to, &event);
    };
    const auto click = [&](QWidget* to, QPointF at) {
        send(to, QEvent::MouseButtonPress, at, Qt::LeftButton);
        send(to, QEvent::MouseButtonRelease, at, Qt::NoButton);
    };

    // Dragging a knob up turns it up, and no further than its top.
    const QPointF volume = panel.KnobRect(2).center();
    send(&panel, QEvent::MouseButtonPress, volume, Qt::LeftButton);
    send(&panel, QEvent::MouseMove, volume - QPointF(0, 30), Qt::LeftButton);
    CHECK(values[2] == 50.0);
    send(&panel, QEvent::MouseMove, volume - QPointF(0, 400), Qt::LeftButton);
    CHECK(values[2] == 100.0);
    send(&panel, QEvent::MouseButtonRelease, volume, Qt::NoButton);
    // A control that is greyed out in the app does not move from here either.
    live = false;
    send(&panel, QEvent::MouseButtonPress, volume, Qt::LeftButton);
    send(&panel, QEvent::MouseMove, volume + QPointF(0, 90), Qt::LeftButton);
    send(&panel, QEvent::MouseButtonRelease, volume, Qt::NoButton);
    CHECK(values[2] == 100.0);
    live = true;

    // Each lamp answers to its own button.
    for (int i = 0; i < 4; ++i) click(&panel, panel.SwitchRect(i).center());
    for (const bool lamp : lamps) CHECK(lamp);
    click(&panel, panel.SwitchRect(2).center());
    CHECK_FALSE(lamps[2]);
    CHECK(lamps[0]);

    // Left to right: gain 1, gain 2, the input and output equalisers, volume, phones.
    CHECK(bound == std::vector<int>{5, 5, 3, 3});
    EqStyleWidget* in = panel.Equaliser(true, 0);
    EqStyleWidget* inRight = panel.Equaliser(true, 1);
    EqStyleWidget* out = panel.Equaliser(false, 0);
    EqStyleWidget* outRight = panel.Equaliser(false, 1);
    REQUIRE((in && inRight && out && outRight));
    // Side by side: In 1, In 2, Out 1, Out 2.
    CHECK(in->geometry().right() < inRight->geometry().left());
    CHECK(inRight->geometry().right() < out->geometry().left());
    CHECK(out->geometry().right() < outRight->geometry().left());
    CHECK(in->geometry().top() == outRight->geometry().top());
    CHECK(panel.rect().contains(outRight->geometry()));
    CHECK(panel.KnobRect(0).right() < panel.KnobRect(1).left());
    CHECK(panel.KnobRect(1).right() < in->geometry().left());
    CHECK(outRight->geometry().right() < panel.KnobRect(2).left());
    CHECK(panel.KnobRect(2).right() < panel.KnobRect(3).left());

    // A column on the screen sets that equaliser, and only that one.
    click(in, QPointF(in->width() * 0.25, 8.0));
    CHECK(tx[2]->value() > 0);
    for (const QSpinBox* spin : rx) CHECK(spin->value() == 0);
    // In 2 is the same equaliser.
    click(inRight, QPointF(inRight->width() * 0.85, 8.0));
    CHECK(tx[8]->value() > 0);

    // Moved over RX2, the Out equalisers are bound to RX2's; the In ones stay.
    bound.clear();
    receiver = 2;
    QElapsedTimer moved;
    moved.start();
    while (moved.elapsed() < 400 && bound.size() < 2) QApplication::processEvents();
    CHECK(bound == std::vector<int>{4, 4});
    CHECK(panel.Equaliser(true, 0) == in);
    REQUIRE(panel.Equaliser(false, 1));
    CHECK(panel.Equaliser(false, 1)->isVisible());

    if (const char* dir = std::getenv("HL2_SNAPSHOT")) {
        lamps[2] = false;
        tx[6]->setValue(-6);
        rx[1]->setValue(8);
        QElapsedTimer wait;
        wait.start();
        while (wait.elapsed() < 300) QApplication::processEvents();
        panel.grab().save(QString::fromLocal8Bit(dir) + "/panel_v2.png");
        panel.resize(1140, 330);
        panel.grab().save(QString::fromLocal8Bit(dir) + "/panel_v2_large.png");
    }
    qDeleteAll(tx);
    qDeleteAll(rx);
}

TEST_CASE("Audio interface panel, Solo style: three knobs, four lamps, no equalisers, a round direct button", "[panel]") {
    static int argc = 1; static char a0[] = "t"; static char* argv[] = {a0, nullptr};
    if (!QApplication::instance()) new QApplication(argc, argv);
    using namespace hl2::gui;

    double values[3] = {0, 50, 30};
    bool lamps[4] = {false, false, false, false};
    InterfacePanelHooks hooks;
    const char* names[] = {"Gain (mic)", "Gain (drive)", "Monitor"};
    for (int i = 0; i < 3; ++i) {
        PanelKnob k;
        k.label = names[i];
        k.suffix = "%";
        k.value = [&values, i] { return values[i]; };
        k.minimum = [] { return 0.0; };
        k.maximum = [] { return 100.0; };
        k.set = [&values, i](double v) { values[i] = v; };
        hooks.knobs.push_back(k);
    }
    const char* switches[] = {"48V", "Air", "Inst", "Direct"};
    const QColor colours[] = {{53, 217, 107}, {255, 210, 61}, {255, 74, 61}, {53, 217, 107}};
    for (int i = 0; i < 4; ++i)
        hooks.switches.push_back({switches[i], [&lamps, i] { return lamps[i]; }, [&lamps, i] { lamps[i] = !lamps[i]; }, {}, colours[i]});
    int bound = 0;
    hooks.bindEq = [&bound](EqStyleWidget*, int) { ++bound; };

    InterfacePanel panel(hooks, nullptr, PanelStyle::Solo);
    panel.resize(InterfacePanel::kSoloWidth, InterfacePanel::kHeight);
    panel.show();
    CHECK(bound == 0);
    CHECK(panel.findChildren<QWidget*>().isEmpty());
    CHECK(panel.sizeHint() == QSize(InterfacePanel::kSoloWidth, InterfacePanel::kHeight));

    const auto send = [&panel](QEvent::Type type, QPointF at, Qt::MouseButtons held) {
        QMouseEvent event(type, at, at, Qt::LeftButton, held, Qt::NoModifier);
        QApplication::sendEvent(&panel, &event);
    };
    for (int i = 0; i < 4; ++i) {
        send(QEvent::MouseButtonPress, panel.SwitchRect(i).center(), Qt::LeftButton);
        send(QEvent::MouseButtonRelease, panel.SwitchRect(i).center(), Qt::NoButton);
    }
    for (const bool lamp : lamps) CHECK(lamp);
    for (int i = 0; i < 3; ++i) {
        send(QEvent::MouseButtonPress, panel.KnobRect(i).center(), Qt::LeftButton);
        send(QEvent::MouseMove, panel.KnobRect(i).center() - QPointF(0, 400), Qt::LeftButton);
        send(QEvent::MouseButtonRelease, panel.KnobRect(i).center(), Qt::NoButton);
        CHECK(values[i] == 100.0);
    }
    // The direct button is small, round and to the right of the monitor knob, and everything is on the panel.
    const QRectF direct = panel.SwitchRect(3);
    CHECK(direct.width() == direct.height());
    CHECK(direct.left() > panel.KnobRect(2).right());
    for (int i = 0; i < 4; ++i) CHECK(QRectF(panel.rect()).contains(panel.SwitchRect(i)));

    if (const char* dir = std::getenv("HL2_SNAPSHOT")) {
        lamps[1] = lamps[2] = false;
        values[0] = 50;
        values[2] = 30;
        QApplication::processEvents();
        panel.grab().save(QString::fromLocal8Bit(dir) + "/panel_solo.png");
    }
}

TEST_CASE("A HUD panel over the spectrum draws the spot names on top of itself", "[panel]") {
    static int argc = 1; static char a0[] = "t"; static char* argv[] = {a0, nullptr};
    if (!QApplication::instance()) new QApplication(argc, argv);
    using namespace hl2::gui;

    QWidget spectrum;
    spectrum.setGeometry(100, 100, 400, 200);
    spectrum.show();
    SpotSource source(&spectrum);
    QWidget hud;
    hud.setGeometry(150, 120, 200, 100);
    QPalette black;
    black.setColor(QPalette::Window, Qt::black);
    hud.setPalette(black);
    hud.setAutoFillBackground(true);
    hud.show();
    auto* layer = new HudSpotLayer(&hud);
    layer->SetOn(true);
    QApplication::processEvents();

    const auto reds = [&hud] {
        const QImage picture = hud.grab().toImage();
        int count = 0;
        for (int y = 0; y < picture.height(); ++y)
            for (int x = 0; x < picture.width(); ++x) {
                const QColor c = picture.pixelColor(x, y);
                if (c.red() > 150 && c.green() < 80 && c.blue() < 80) ++count;
            }
        return count;
    };

    // A spot away from the panel: nothing is covered.
    source.NotePainted({{14074000.0, "G4ABC", 10, 2, 40, 20, 24, 24}}, Qt::red, QFont());
    layer->Follow();
    CHECK_FALSE(layer->isVisible());
    CHECK(reds() == 0);

    // One behind the panel is drawn over it.
    source.ForgetPaintedSpots();
    source.NotePainted({{14074000.0, "G4ABC", 120, 100, 60, 60, 64, 64}}, Qt::red, QFont());
    layer->Follow();
    CHECK(layer->isVisible());
    CHECK(reds() > 0);

    // The same window shown as an ordinary one, not a HUD, draws none.
    layer->SetOn(false);
    CHECK_FALSE(layer->isVisible());
}

TEST_CASE("Brushed aluminium: lettering colour and the panel's menu", "[panel]") {
    static int argc = 1; static char a0[] = "t"; static char* argv[] = {a0, nullptr};
    if (!QApplication::instance()) new QApplication(argc, argv);
    using namespace hl2::gui;

    CHECK(InkOn(QColor(230, 230, 230)).lightness() < 80);
    CHECK(InkOn(QColor(20, 20, 24)).lightness() > 180);

    InterfacePanelHooks hooks;
    InterfacePanel panel(hooks, nullptr, PanelStyle::Solo);
    QMenu menu;
    panel.FillMenu(menu);
    REQUIRE(menu.actions().size() == 1);
    CHECK(menu.actions().front()->menu()->actions().size() > 8);
}
