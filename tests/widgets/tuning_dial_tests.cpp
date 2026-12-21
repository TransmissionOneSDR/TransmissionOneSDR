// View > Tuning Dial (2026-11-30): the on-screen copy of the Loupedeck CT dial. A pretend radio records what the window asks for.
#include <vector>

#include <QTimer>
#include <QPushButton>
#include <QMenu>
#include <QContextMenuEvent>
#include <QAction>
#include <QGridLayout>
#include <QApplication>
#include <QCoreApplication>
#include <QImage>
#include <QKeyEvent>
#include <QPainter>
#include <QMouseEvent>
#include <QSettings>
#include <QTemporaryDir>
#include <QWheelEvent>
#include <catch2/catch_test_macros.hpp>

#include "tuning_dial_window.hpp"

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

// The window remembers its view, step and place: send that to a throwaway folder, never to the real settings.
struct ThrowawaySettings {
    QTemporaryDir folder;
    QSettings::Format oldFormat = QSettings::defaultFormat();
    QString oldOrganisation = QCoreApplication::organizationName();
    QString oldApplication = QCoreApplication::applicationName();
    ThrowawaySettings() {
        QCoreApplication::setOrganizationName("hl2-tests");
        QCoreApplication::setApplicationName("tuning-dial");
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder.path());
        QSettings::setDefaultFormat(QSettings::IniFormat);
    }
    ~ThrowawaySettings() {
        QSettings::setDefaultFormat(oldFormat);
        QCoreApplication::setOrganizationName(oldOrganisation);
        QCoreApplication::setApplicationName(oldApplication);
    }
};

struct PretendRadio {
    DialRadioState state;
    std::vector<std::pair<int, long long>> tuned;
    std::vector<std::pair<int, int>> volumes;
    PretendRadio() {
        state.connected = true;
        state.frequencyHz = {14'074'000, 7'100'000};
        state.mode = {"USB", "LSB"};
        state.volumePercent = {40, 60};
        state.signalDbm = {-72.0, -97.0};
        state.filterWidthHz = 2700;
    }
    DialHost Host() {
        return {[this] { return state; },
                [this](int rx, long long hz) {
                    tuned.emplace_back(rx, hz);
                    state.frequencyHz[static_cast<size_t>(rx)] = hz;
                },
                [this](int rx, int percent) {
                    volumes.emplace_back(rx, percent);
                    state.volumePercent[static_cast<size_t>(rx)] = percent;
                }};
    }
};
}  // namespace

TEST_CASE("The dial's signal text and limits", "[dial]") {
    CHECK(DialSignalText(-140.0) == "Signal S0");
    CHECK(DialSignalText(-97.0) == "Signal S5");
    CHECK(DialSignalText(-73.0) == "Signal S9");
    CHECK(DialSignalText(-63.0) == "Signal S9+10 dB");
    CHECK(DialSignalFraction(-200.0) == 0.0);
    CHECK(DialSignalFraction(0.0) == 1.0);
    CHECK(DialTunedHz(14'074'000, 100) == 14'074'100);
    CHECK(DialTunedHz(53'999'950, 1000) == 54'000'000);
    CHECK(DialTunedHz(100'050, -1000) == 100'000);
    CHECK(DialTunedHz(60'000'000, 100) == 60'000'000);   // already above the limit: no jump down
    CHECK(DialTunedHz(60'000'000, -100) == 59'999'900);
}

TEST_CASE("The RX1 view tunes RX1 and a tap changes the step", "[dial]") {
    EnsureApp();
    ThrowawaySettings settings;
    PretendRadio radio;
    TuningDialWindow window(radio.Host());
    CHECK(window.View() == DialView::Rx1);
    CHECK(window.Face().header == "RX1  USB  2.7k");
    CHECK(window.Face().main == "14.074.000");
    CHECK(window.Face().middle == "Signal S9+1 dB");
    CHECK(window.Face().footer == "step 100 Hz");
    window.Turn(3);
    REQUIRE(radio.tuned.size() == 1);
    CHECK(radio.tuned.back() == std::pair<int, long long>{0, 14'074'300});
    CHECK(window.Face().main == "14.074.300");
    window.Tap();
    CHECK(window.Face().footer == "step 1 kHz");
    window.Turn(-1);
    CHECK(radio.tuned.back() == std::pair<int, long long>{0, 14'073'300});
    window.Tap();
    CHECK(window.Face().footer == "step 5 kHz");
    window.Turn(1);
    CHECK(radio.tuned.back() == std::pair<int, long long>{0, 14'078'300});
    window.Tap();
    CHECK(window.Face().footer == "step 10 Hz");
    CHECK(radio.volumes.empty());
}

TEST_CASE("The screen buttons take the chosen rows and columns, and remember them", "[dial]") {
    EnsureApp();
    ThrowawaySettings settings;
    PretendRadio radio;
    {
        TuningDialWindow window(radio.Host());
        CHECK(window.ButtonColumns() == 4);
        CHECK(window.ButtonRows() == 5);
        window.SetButtonColumns(9);
        CHECK(window.ButtonRows() == 2);
        const auto* grid = window.findChild<QGridLayout*>();
        REQUIRE(grid);
        CHECK(grid->count() == kDialViewCount);
        int row = 0, column = 0, rowSpan = 0, columnSpan = 0;
        grid->getItemPosition(grid->indexOf(grid->itemAtPosition(1, 8)->widget()), &row, &column, &rowSpan, &columnSpan);
        CHECK(row == 1);
        CHECK(column == 8);
        window.SetButtonColumns(99);
        CHECK(window.ButtonColumns() == kDialViewCount);
        CHECK(window.ButtonRows() == 1);
        window.SetButtonColumns(3);
    }
    TuningDialWindow again(radio.Host());
    CHECK(again.ButtonColumns() == 3);
    CHECK(again.ButtonRows() == 6);
}

TEST_CASE("A right click on the dial or a button offers the rows and columns", "[dial]") {
    EnsureApp();
    ThrowawaySettings settings;
    PretendRadio radio;
    TuningDialWindow window(radio.Host());
    window.show();
    // Right-clicks `target`, notes the menu's entries, and picks `choice` from the named submenu.
    const auto rightClick = [](QWidget* target, const QString& submenu, const QString& choice) {
        QStringList entries;
        QTimer::singleShot(0, [&] {
            auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
            if (!menu) return;
            for (QAction* action : menu->actions()) {
                entries << action->text();
                if (action->text() != submenu) continue;
                for (QAction* item : action->menu()->actions()) {
                    if (item->text() == choice) item->trigger();
                }
            }
            menu->close();
        });
        const QPoint middle = target->rect().center();
        QContextMenuEvent event(QContextMenuEvent::Mouse, middle, target->mapToGlobal(middle));
        QApplication::sendEvent(target, &event);
        QApplication::processEvents();
        return entries;
    };
    QPushButton* button = window.findChildren<QPushButton*>().front();
    CHECK(rightClick(button, "Button rows", "2") == QStringList{"Button rows", "Button columns"});
    CHECK(window.ButtonColumns() == 9);
    CHECK(window.View() == DialView::Rx1);   // the right button does not choose the screen
    QWidget* dial = nullptr;
    for (QWidget* widget : window.findChildren<QWidget*>()) {
        if (widget->accessibleName() == "Tuning dial") dial = widget;
    }
    REQUIRE(dial);
    const QStringList onDial = rightClick(dial, "Button columns", "1");
    CHECK(onDial.contains("Dial look"));
    CHECK(onDial.contains("Button columns"));
    CHECK(window.ButtonColumns() == 1);
    QApplication::processEvents();
    WARN("one column needs " << window.minimumSizeHint().width() << " x " << window.minimumSizeHint().height());
    window.SetButtonColumns(kDialViewCount);
    QApplication::processEvents();
    WARN("one row needs " << window.minimumSizeHint().width() << " x " << window.minimumSizeHint().height());
}

TEST_CASE("The dial window goes back to its usual size after many columns", "[dial]") {
    EnsureApp();
    ThrowawaySettings settings;
    PretendRadio radio;
    TuningDialWindow window(radio.Host());
    window.show();
    QApplication::processEvents();
    const QSize usual = window.size();
    window.SetButtonColumns(kDialViewCount);
    QApplication::processEvents();
    CHECK(window.width() > usual.width() + 400);
    window.SetButtonColumns(4);
    QApplication::processEvents();
    CHECK(window.width() <= std::max(usual.width(), window.minimumSizeHint().width()));
    window.SetButtonColumns(1);
    QApplication::processEvents();
    window.SetButtonColumns(4);
    QApplication::processEvents();
    CHECK(window.height() <= std::max(usual.height(), window.minimumSizeHint().height()));
}

TEST_CASE("The dial does not tune while transmitting, disconnected or with RX2 off", "[dial]") {
    EnsureApp();
    ThrowawaySettings settings;
    PretendRadio radio;
    TuningDialWindow window(radio.Host());

    radio.state.transmitting = true;
    radio.state.haveTxMeters = true;
    radio.state.txWatts = 4.5;
    radio.state.txSwr = 1.3;
    window.Turn(5);
    window.Refresh();
    CHECK(window.Face().header == "TX");
    CHECK(window.Face().middle == "4.5 W  SWR 1.3");
    CHECK(window.Face().footer == "dial locked");
    window.SelectView(DialView::Rx2);
    radio.state.rx2On = true;
    window.Turn(5);
    CHECK(radio.tuned.empty());

    radio.state.transmitting = false;
    radio.state.rx2On = false;
    window.Turn(5);
    window.Refresh();
    CHECK(window.Face().main == "off");
    CHECK(radio.tuned.empty());

    radio.state.connected = false;
    window.SelectView(DialView::Rx1);
    window.Turn(5);
    CHECK(window.Face().middle == "not connected");
    CHECK(radio.tuned.empty());
}

TEST_CASE("The RX2 view tunes RX2 only", "[dial]") {
    EnsureApp();
    ThrowawaySettings settings;
    PretendRadio radio;
    radio.state.rx2On = true;
    TuningDialWindow window(radio.Host());
    window.SelectView(DialView::Rx2);
    CHECK(window.Face().header == "RX2  LSB");
    CHECK(window.Face().middle == "Signal S5");
    window.Turn(-2);
    REQUIRE(radio.tuned.size() == 1);
    CHECK(radio.tuned.back() == std::pair<int, long long>{1, 7'099'800});
}

TEST_CASE("The Volume view changes volume, switches receiver and stays within 0 to 100", "[dial]") {
    EnsureApp();
    ThrowawaySettings settings;
    PretendRadio radio;
    TuningDialWindow window(radio.Host());
    window.SelectView(DialView::Volume);
    CHECK(window.Face().footer == "RX2 is off");
    window.Tap();   // RX2 is off: stays on RX1
    window.Turn(5);
    CHECK(radio.volumes.back() == std::pair<int, int>{0, 45});
    radio.state.rx2On = true;
    window.Tap();
    CHECK(window.Face().header == "RX2 VOLUME");
    window.Turn(100);
    CHECK(radio.volumes.back() == std::pair<int, int>{1, 100});
    const size_t count = radio.volumes.size();
    window.Turn(1);   // already at the top
    CHECK(radio.volumes.size() == count);
    radio.state.rx2On = false;
    window.Turn(-1);
    CHECK(radio.volumes.back() == std::pair<int, int>{0, 44});
    CHECK(radio.tuned.empty());
}

TEST_CASE("The round dial is turned by wheel, dragging and keys, and a click is a tap", "[dial]") {
    EnsureApp();
    DialScreenWidget dial;
    dial.resize(300, 300);
    int clicks = 0, taps = 0;
    dial.turned = [&](int n) { clicks += n; };
    dial.tapped = [&] { ++taps; };

    const auto wheel = [&](int delta) {
        QWheelEvent event({150, 150}, {150, 150}, {}, {0, delta}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(&dial, &event);
    };
    wheel(120);
    wheel(-240);
    CHECK(clicks == -1);
    wheel(60);
    CHECK(clicks == -1);
    wheel(60);   // two halves make one click
    CHECK(clicks == 0);

    const auto mouse = [&](QEvent::Type type, QPointF at) {
        QMouseEvent event(type, at, at, Qt::LeftButton, type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&dial, &event);
    };
    mouse(QEvent::MouseButtonPress, {250, 150});     // 3 o'clock
    mouse(QEvent::MouseMove, {150, 250});            // a quarter turn clockwise to 6 o'clock
    mouse(QEvent::MouseButtonRelease, {150, 250});
    CHECK(clicks == 7);
    CHECK(taps == 0);
    mouse(QEvent::MouseButtonPress, {150, 150});
    mouse(QEvent::MouseButtonRelease, {151, 150});
    CHECK(taps == 1);

    const auto key = [&](int code) {
        QKeyEvent event(QEvent::KeyPress, code, Qt::NoModifier);
        QCoreApplication::sendEvent(&dial, &event);
    };
    key(Qt::Key_Up);
    key(Qt::Key_Down);
    key(Qt::Key_Right);
    CHECK(clicks == 8);
    key(Qt::Key_Return);
    CHECK(taps == 2);
    key(Qt::Key_Space);   // left alone: Space may be a transmit key elsewhere in the program
    CHECK(taps == 2);
}

TEST_CASE("The dial window follows the CT's dial and takes over its step", "[dial]") {
    EnsureApp();
    ThrowawaySettings settings;
    PretendRadio radio;
    radio.state.rx2On = true;
    std::optional<CtDialScreen> ct;
    DialHost host = radio.Host();
    host.ctDial = [&ct] { return ct; };
    TuningDialWindow window(host);
    CHECK_FALSE(window.FollowingCt());

    const auto shows = [&](const char* screen, const char* header, const char* main, const char* footer) {
        DialFace face;
        face.header = header;
        face.main = main;
        face.footer = footer;
        ct = CtDialScreen{screen, face};
        window.Refresh();
    };
    shows("rx2", "RX2  LSB", "7.100.000", "step 5 kHz");
    CHECK(window.FollowingCt());
    CHECK(window.View() == DialView::Rx2);
    CHECK(window.Face() == ct->face);
    window.Turn(1);
    CHECK(radio.tuned.back() == std::pair<int, long long>{1, 7'105'000});

    window.Tap();   // here only: back to this window's own view, one step on from the CT's
    CHECK_FALSE(window.FollowingCt());
    CHECK(window.Face().footer == "step 10 Hz");
    window.Refresh();   // the CT has not changed, so it does not take the window back
    CHECK_FALSE(window.FollowingCt());
    shows("rx2", "RX2  LSB", "7.105.000", "step 1 kHz");
    CHECK(window.FollowingCt());
    CHECK(window.Face().footer == "step 1 kHz");

    shows("volume", "RX2 VOLUME", "60%", "tap for RX1");
    CHECK(window.View() == DialView::Volume);
    window.Turn(1);
    CHECK(radio.volumes.back() == std::pair<int, int>{1, 61});

    shows("filter", "RX1 FILTER  USB", "2.4k", "step 50 Hz");
    CHECK(window.View() == DialView::Filter);
    CHECK(window.Face().main == "2.4k");
    window.Tap();   // this window's own filter step, one on from the CT's 50 Hz
    CHECK_FALSE(window.FollowingCt());
    CHECK(window.Face().footer == "step 100 Hz");

    window.SelectView(DialView::Rx1);
    CHECK_FALSE(window.FollowingCt());
    CHECK(window.Face().main == "14.074.000");
    CHECK(window.Face().footer == "step 1 kHz");   // kept from the CT

    shows("rx1", "TX", "14.074.000", "dial locked");
    CHECK(window.Face().footer == "dial locked");
    ct.reset();
    window.Refresh();
    CHECK_FALSE(window.FollowingCt());
    CHECK(window.Face().footer == "step 1 kHz");
}

namespace {
struct Controls {
    std::vector<int> filter, squelch, rotatorGo;
    std::vector<bool> squelchOn;
    std::vector<QString> agc;
    std::vector<std::pair<int, bool>> noise;
    int rotatorStops = 0;
    QString refusal;
    DialHost Host(PretendRadio& radio) {
        DialHost host = radio.Host();
        host.setFilterWidth = [this, &radio](int hz) { filter.push_back(hz); radio.state.filterWidthHz = hz; };
        host.setSquelch = [this, &radio](int percent) { squelch.push_back(percent); radio.state.squelchPercent = percent; };
        host.setSquelchOn = [this, &radio](bool on) { squelchOn.push_back(on); radio.state.squelchOn = on; };
        host.setAgc = [this, &radio](const QString& mode) { agc.push_back(mode); radio.state.agc = mode; };
        host.setNoise = [this, &radio](int which, bool on) {
            noise.emplace_back(which, on);
            radio.state.noise[static_cast<size_t>(which)] = on;
        };
        host.rotatorGo = [this](int degrees) { rotatorGo.push_back(degrees); return refusal; };
        host.rotatorStop = [this] { ++rotatorStops; };
        return host;
    }
};
}  // namespace

TEST_CASE("The dial's receiver setting screens change only their own setting", "[dial]") {
    EnsureApp();
    ThrowawaySettings settings;
    PretendRadio radio;
    radio.state.squelchPercent = 16;
    radio.state.agc = "med";
    Controls controls;
    TuningDialWindow window(controls.Host(radio));

    window.SelectView(DialView::Filter);
    window.Turn(2);
    CHECK(controls.filter.back() == 2800);
    window.Turn(-1000);
    CHECK(controls.filter.back() == 100);

    window.SelectView(DialView::Squelch);
    CHECK(window.Face().main == "16%");
    window.Turn(-3);
    CHECK(controls.squelch.back() == 13);
    window.Turn(200);
    CHECK(controls.squelch.back() == 100);
    window.Tap();
    CHECK(controls.squelchOn.back());
    CHECK(window.Face().middle == "on");

    window.SelectView(DialView::Agc);
    CHECK(window.Face().main == "Medium");
    window.Turn(5);
    CHECK(controls.agc.back() == "fast");
    window.Turn(1);
    CHECK(controls.agc.size() == 1);

    window.SelectView(DialView::Noise);
    window.Turn(-1);
    CHECK(window.Face().main == "Notch");
    window.Tap();
    CHECK(controls.noise.back() == std::pair<int, bool>{3, true});

    radio.state.connected = false;
    window.Tap();
    window.SelectView(DialView::Squelch);
    window.Turn(1);
    CHECK(controls.noise.size() == 1);
    CHECK(controls.squelch.size() == 2);
    CHECK(radio.tuned.empty());
    CHECK(radio.volumes.empty());
}

TEST_CASE("The dial tunes to a spot only while receiving, and display screens change nothing", "[dial]") {
    EnsureApp();
    ThrowawaySettings settings;
    PretendRadio radio;
    radio.state.spots = {{"G4ABC", "CW", 14'010'000}, {"K1XYZ", "FT8", 14'074'000 + 500}};
    Controls controls;
    TuningDialWindow window(controls.Host(radio));
    window.SelectView(DialView::Spots);
    CHECK(window.Face().main == "G4ABC");
    window.Turn(1);
    CHECK(window.Face().main == "K1XYZ");
    radio.state.transmitting = true;
    window.Tap();
    CHECK(radio.tuned.empty());
    radio.state.transmitting = false;
    window.Tap();
    CHECK(radio.tuned.back() == std::pair<int, long long>{0, 14'074'500});

    const size_t tuned = radio.tuned.size();
    for (DialView view : {DialView::Decodes, DialView::TxMeters, DialView::Status, DialView::PureSignal, DialView::Amplifier,
                          DialView::Antenna, DialView::Keyer}) {
        window.SelectView(view);
        window.Turn(4);
        window.Tap();
        CHECK_FALSE(window.Face().header.isEmpty());
    }
    CHECK(radio.tuned.size() == tuned);
    CHECK(radio.volumes.empty());
    CHECK(controls.filter.empty());
    CHECK(controls.rotatorGo.empty());
    CHECK(controls.rotatorStops == 0);
}

TEST_CASE("The dial's rotator moves only on a click, and an old pick is dropped", "[dial]") {
    EnsureApp();
    ThrowawaySettings settings;
    PretendRadio radio;
    radio.state.rotator = {true, false, true, false, 90, 0};
    radio.state.utcMs = 1'000'000;
    Controls controls;
    TuningDialWindow window(controls.Host(radio));
    window.SelectView(DialView::Rotator);
    window.Turn(2);
    CHECK(window.Face().middle == QString::fromUtf8("go to 100\xC2\xB0"));
    CHECK(controls.rotatorGo.empty());
    window.Tap();
    CHECK(controls.rotatorGo == std::vector<int>{100});
    radio.state.utcMs += 500;
    window.Tap();   // right after asking: stop
    CHECK(controls.rotatorStops == 1);

    window.Turn(1);
    radio.state.utcMs += 20'000;
    window.Tap();   // the pick has expired
    CHECK(controls.rotatorGo.size() == 1);
    CHECK(controls.rotatorStops == 2);

    radio.state.rotator.connected = false;
    window.Turn(1);
    window.Tap();
    CHECK(controls.rotatorGo.size() == 1);
    CHECK(controls.rotatorStops == 2);
}

TEST_CASE("The dial's clock counts the cycle", "[dial]") {
    DialRadioState state;
    state.utcMs = 3'600'000LL * 14 + 187'000;   // 14:03:07
    const DialFace face = BuildDialFace(state, DialView::Clock, 0, 100);
    CHECK(face.main == "14:03:07");
    CHECK(face.middle == "FT8 even slot");
    CHECK(face.footer == "7.0 of 15 s");
}

// Writes pictures of the views when HL2_DIAL_PREVIEW names a folder, to check the look without opening the program.
TEST_CASE("Tuning dial preview pictures", "[dial]") {
    const QString folder = qEnvironmentVariable("HL2_DIAL_PREVIEW");
    if (folder.isEmpty()) return;
    EnsureApp();
    ThrowawaySettings settings;
    PretendRadio radio;
    radio.state.rx2On = true;
    TuningDialWindow window(radio.Host());
    window.resize(380, 440);
    radio.state.squelchPercent = 16;
    for (const auto& [view, name] : {std::pair{DialView::Rx1, "rx1"}, std::pair{DialView::Volume, "volume"},
                                     std::pair{DialView::Rx2, "rx2"}, std::pair{DialView::Squelch, "squelch"}}) {
        window.SelectView(view);
        CHECK(window.grab().save(folder + "/dial_" + name + ".png"));
    }
    // Every look, on the RX1 face and on the squelch face.
    DialFace rx;
    rx.header = "RX1  USB  2.4k";
    rx.main = "14.205.000";
    rx.middle = "Signal S9+10 dB";
    rx.footer = "step 1 kHz";
    rx.ring = 0.7;
    rx.redFrom = 0.47;
    rx.live = true;
    rx.hz = 14'205'000;
    rx.stepHz = 1000;
    DialFace sq;
    sq.header = "SQUELCH";
    sq.main = "16%";
    sq.ring = 0.16;
    sq.live = true;
    for (int i = 0; i < kDialLookCount; ++i) {
        QImage sheet(640, 320, QImage::Format_ARGB32);
        sheet.fill(QColor(30, 30, 30));
        QPainter painter(&sheet);
        PaintDialFace(painter, QRectF(10, 10, 300, 300), rx, false, static_cast<DialLook>(i));
        PaintDialFace(painter, QRectF(330, 10, 300, 300), sq, false, static_cast<DialLook>(i));
        painter.end();
        CHECK(sheet.save(folder + "/look_" + DialLookName(static_cast<DialLook>(i)) + ".png"));
    }
}

TEST_CASE("Every dial look draws every kind of face, and the look is remembered", "[dial]") {
    EnsureApp();
    ThrowawaySettings settings;
    DialFace frequency;
    frequency.header = "RX1  USB";
    frequency.main = "14.205.000";
    frequency.middle = "Signal S9+10 dB";
    frequency.footer = "step 1 kHz";
    frequency.ring = 0.7;
    frequency.redFrom = 0.47;
    frequency.live = true;
    frequency.hz = 14'205'000;
    frequency.stepHz = 1000;
    DialFace plain;
    plain.header = "SQUELCH";
    plain.main = "16%";
    DialFace compass;
    compass.compass = true;
    compass.azimuthDeg = 90;
    for (int i = 0; i < kDialLookCount; ++i) {
        for (const DialFace* face : {&frequency, &plain, &compass, &frequency}) {
            QImage image(300, 300, QImage::Format_ARGB32);
            image.fill(Qt::transparent);
            QPainter painter(&image);
            PaintDialFace(painter, QRectF(0, 0, 300, 300), *face, false, static_cast<DialLook>(i));
            painter.end();
            // Something was drawn inside the rim: bright pixels (text, marks, ring) well away from the grey rim.
            bool drawn = false;
            for (int y = 40; y < 260 && !drawn; ++y)
                for (int x = 40; x < 260 && !drawn; ++x) drawn = image.pixelColor(x, y).green() > 150;
            CHECK(drawn);
        }
    }
    DialScreenWidget widget;
    widget.SetLook(DialLook::Bezel);
    CHECK(DialScreenWidget().Look() == DialLook::Bezel);
}
