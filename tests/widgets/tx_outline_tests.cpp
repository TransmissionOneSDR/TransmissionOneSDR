// The TX spectrum's voice outline, saved comparison, mouse readout and right-click menu (4 December 2026).
#include <algorithm>
#include <cmath>

#include <QAction>
#include <QApplication>
#include <QImage>
#include <QMenu>
#include <QPainter>
#include <catch2/catch_test_macros.hpp>

#include "tx_outline.hpp"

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
// 101 points from -10 kHz to +10 kHz, all at `level` except one at +2 kHz.
std::vector<float> Frame(float level, float at2k) {
    std::vector<float> db(101, level);
    db[60] = at2k;
    return db;
}
}  // namespace

TEST_CASE("The voice outline holds the peaks of an over and starts again at the next", "[txoutline]") {
    TxVoiceOutline outline;
    outline.Add(Frame(-50, -20), -10000, 10000, 1, 0);
    CHECK(outline.Trace().Empty());   // not keyed

    outline.SetKeyed(true, 1000);
    outline.Add(Frame(-50, -5), -10000, 10000, 1, 1100);
    CHECK(outline.Trace().Empty());   // still settling
    outline.Add(Frame(-50, -20), -10000, 10000, 1, 1500);
    outline.Add(Frame(-40, -30), -10000, 10000, 1, 1600);
    REQUIRE_FALSE(outline.Trace().Empty());
    CHECK(*outline.Trace().LevelAt(2000, 1) == -20.0f);
    CHECK(*outline.Trace().LevelAt(0, 1) == -40.0f);

    outline.SetKeyed(false, 2000);
    outline.Add(Frame(0, 0), -10000, 10000, 1, 2100);
    CHECK(*outline.Trace().LevelAt(2000, 1) == -20.0f);   // stays after unkeying

    outline.SetKeyed(true, 3000);   // a short pause: the same over
    outline.Add(Frame(-60, -10), -10000, 10000, 1, 3500);
    CHECK(*outline.Trace().LevelAt(2000, 1) == -10.0f);
    CHECK(*outline.Trace().LevelAt(0, 1) == -40.0f);

    outline.SetKeyed(false, 4000);
    outline.SetKeyed(true, 20000);   // a new over
    CHECK_FALSE(outline.Trace().Empty());   // the last one shows until there is something new
    outline.Add(Frame(-60, -45), -10000, 10000, 1, 20500);
    CHECK(*outline.Trace().LevelAt(2000, 1) == -45.0f);
    CHECK(*outline.Trace().LevelAt(0, 1) == -60.0f);

    outline.Clear();
    CHECK(outline.Trace().Empty());
}

TEST_CASE("A saved outline survives saving and lines up on the other sideband", "[txoutline]") {
    const TxTrace trace{Frame(-50, -20), -10000, 10000, 1};
    const TxTrace back = TxTrace::Parse(trace.Serialize());
    REQUIRE_FALSE(back.Empty());
    CHECK(back.side == 1);
    CHECK(back.db == trace.db);
    CHECK(*back.LevelAt(2000, 1) == -20.0f);
    CHECK(*back.LevelAt(-2000, -1) == -20.0f);   // taken on USB, shown on LSB
    CHECK(*back.LevelAt(2000, 0) == -20.0f);
    CHECK_FALSE(back.LevelAt(15000, 1).has_value());
    CHECK(TxTrace::Parse(QByteArray("rubbish")).Empty());
    CHECK(TxTrace::Parse(trace.Serialize().left(40)).Empty());

    CHECK(TxSideOf(70, 2770) == 1);
    CHECK(TxSideOf(-2770, -70) == -1);
    CHECK(TxSideOf(-3000, 3000) == 0);
    CHECK(TxAudioHzText(2350, 1) == "2,350 Hz");
    CHECK(TxAudioHzText(-2350, -1) == "2,350 Hz");
    CHECK(TxAudioHzText(-500, 1) == "-500 Hz");
    CHECK(TxAudioHzText(-500, 0) == "500 Hz");
}

TEST_CASE("The readout gives the frequency and the levels, and the change against the saved outline", "[txoutline]") {
    const TxTrace now{Frame(-50, -20), -10000, 10000, 1};
    const TxTrace before{Frame(-50, -26), -10000, 10000, 1};
    TxOverlay o;
    o.area = QSize(100, 120);
    o.viewLoOffsetHz = -5000;
    o.viewHiOffsetHz = 5000;
    o.side = 1;
    o.outline = &now;
    CHECK(TxReadoutLines(o).isEmpty());   // no pointer
    o.pointer = QPoint(69, 40);           // +1950 Hz
    o.liveDb = -33.0f;
    QStringList lines = TxReadoutLines(o);
    REQUIRE(lines.size() == 4);
    CHECK(lines[0] == "1,950 Hz");
    CHECK(lines[1] == "Now -33 dB");
    CHECK(lines[2] == "Outline -20 dB");
    CHECK(lines[3] == "Right-click to compare");
    o.saved = &before;
    lines = TxReadoutLines(o);
    REQUIRE(lines.size() == 5);
    CHECK(lines[3] == "Saved -26 dB");
    CHECK(lines[4] == "Change +6 dB");
    o.options.showReadout = false;
    CHECK(TxReadoutLines(o).isEmpty());
}

TEST_CASE("The TX spectrum menu offers what applies and reports the choices", "[txoutline]") {
    EnsureApp();
    QMenu menu;
    QAction* last = menu.addAction("Hide this window");
    TxMenuState state;
    TxViewOptions chosen;
    int saves = 0, style = -1;
    TxMenuHooks hooks;
    hooks.options = [&](const TxViewOptions& o) { chosen = o; };
    hooks.save = [&] { ++saves; };
    hooks.widthStyle = [&](int s) { style = s; };
    InsertTxSpectrumChoices(menu, last, state, hooks);
    const auto find = [&menu](const char* name) { return menu.findChild<QAction*>(name); };
    CHECK(menu.actions().constLast() == last);
    CHECK_FALSE(find("txSave")->isEnabled());
    CHECK_FALSE(find("txRemoveSaved")->isEnabled());
    CHECK_FALSE(find("txResetZoom")->isEnabled());
    CHECK(find("txKeepOutline")->isChecked());
    find("txShowLive")->trigger();
    CHECK_FALSE(chosen.showLive);
    CHECK(chosen.keepOutline);

    QMenu second;
    state.haveOutline = true;
    InsertTxSpectrumChoices(second, nullptr, state, hooks);
    second.findChild<QAction*>("txSave")->trigger();
    CHECK(saves == 1);
    for (QMenu* sub : second.findChildren<QMenu*>()) {
        if (sub->title() == "Width display") sub->actions().at(2)->trigger();
    }
    CHECK(style == 2);
}

TEST_CASE("The outlines and the readout draw over the trace", "[txoutline]") {
    EnsureApp();
    std::vector<float> voice(2001), earlier(2001), live(2001);
    for (int i = 0; i < 2001; ++i) {
        const double hz = -10000 + i * 10.0;
        const bool in = hz > 70 && hz < 2770;
        const double ripple = 6 * std::sin(hz / 170.0) + 3 * std::sin(hz / 47.0);
        voice[static_cast<size_t>(i)] = static_cast<float>(in ? -12 - hz / 190 + ripple : -76);
        earlier[static_cast<size_t>(i)] = static_cast<float>(in ? -26 + hz / 900 + ripple : -76);
        live[static_cast<size_t>(i)] = voice[static_cast<size_t>(i)] - 18;
    }
    const TxTrace now{voice, -10000, 10000, 1};
    const TxTrace saved{earlier, -10000, 10000, 1};
    QImage image(760, 260, QImage::Format_ARGB32_Premultiplied);
    image.fill(QColor(9, 24, 38));
    QImage plain = image;
    QPainter p(&image);
    p.setRenderHint(QPainter::Antialiasing);
    QPolygonF trace;
    for (int x = 0; x < 760; ++x) {
        const double hz = -3300 + (x + 0.5) / 760 * 6600;
        const float db = live[static_cast<size_t>((hz + 10000) / 10)];
        trace << QPointF(x, 260 - (std::clamp(db, -80.0f, 20.0f) + 80) / 100 * 260);
    }
    p.setPen(QPen(QColor(80, 220, 110), 1));
    p.drawPolyline(trace);
    TxOverlay o;
    o.area = QSize(760, 260);
    o.viewLoOffsetHz = -3300;
    o.viewHiOffsetHz = 3300;
    o.side = 1;
    o.state = TxState::OnAir;
    o.outline = &now;
    o.saved = &saved;
    o.pointer = QPoint(560, 110);
    o.liveDb = -41.0f;
    PaintTxOverlay(p, o);
    p.end();
    CHECK(image != plain);
    const QString out = qEnvironmentVariable("HL2_TX_OVERLAY_PICTURE");
    if (!out.isEmpty()) CHECK(image.save(out));
}
