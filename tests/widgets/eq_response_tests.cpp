// The equaliser graph's line (2026-11-29): WDSP's own rule, drawn through the band points. That the rule matches the audio is
// checked in tests/wdsp (it needs the receiver).
#include <cmath>
#include <vector>

#include <QApplication>
#include <QDoubleSpinBox>
#include <QHelpEvent>
#include <QToolTip>
#include <catch2/catch_test_macros.hpp>

#include "eq_curve_widget.hpp"
#include "eq_response.hpp"

using namespace hl2::gui;

TEST_CASE("Equaliser response: straight in Hz between bands, steep beyond the ends, preamp added", "[eqresponse]") {
    const std::vector<double> hz{100.0, 200.0, 1000.0};
    const std::vector<double> db{0.0, 10.0, -10.0};
    CHECK(WdspEqResponseDb(hz, db, 0.0, 100.0) == 0.0);
    CHECK(WdspEqResponseDb(hz, db, 0.0, 200.0) == 10.0);
    CHECK(std::abs(WdspEqResponseDb(hz, db, 0.0, 150.0) - 5.0) < 1e-9);    // half way in Hz
    CHECK(std::abs(WdspEqResponseDb(hz, db, 0.0, 600.0) - 0.0) < 1e-9);
    CHECK(std::abs(WdspEqResponseDb(hz, db, 3.0, 600.0) - 3.0) < 1e-9);
    CHECK(std::abs(WdspEqResponseDb(hz, db, 0.0, 10.0) - -80.0) < 1e-9);   // a decade below the first band
    CHECK(std::abs(WdspEqResponseDb(hz, db, 0.0, 10000.0) - -90.0) < 1e-9);
    CHECK(WdspEqResponseDb({}, {}, 5.0, 1000.0) == 0.0);
    CHECK(WdspEqResponseDb(std::vector<double>{500.0}, std::vector<double>{4.0}, 0.0, 500.0) == 4.0);
}

TEST_CASE("Equaliser graph draws the applied response through its band points, and only when asked", "[eqresponse]") {
    if (!QCoreApplication::instance()) {
        static int argc = 1;
        static char arg0[] = "hl2_widget_tests";
        static char* argv[] = {arg0, nullptr};
        static QApplication app(argc, argv);
    }
    QDoubleSpinBox a, b, c;
    for (QDoubleSpinBox* spin : {&a, &b, &c}) spin->setRange(-20, 20);
    b.setValue(10.0);
    EqCurveWidget graph;
    graph.SetFrequencies({100.0, 1000.0, 2000.0});
    graph.SetGainSpins({&a, &b, &c});
    const auto at = [&](double hz) {
        double best = 1e9, value = 0.0;
        for (const auto& [f, g] : graph.CurvePoints()) {
            if (std::abs(f - hz) < best) { best = std::abs(f - hz); value = g; }
        }
        return value;
    };
    CHECK(std::abs(at(100.0) - 0.0) < 0.2);   // the smooth line also passes through the points
    graph.SetShowAppliedResponse(true);
    CHECK(std::abs(at(1000.0) - 10.0) < 1e-6);
    CHECK(std::abs(at(316.0) - 10.0 * (316.0 - 100.0) / 900.0) < 0.2);   // straight in Hz: well under half way at the log mid-point
    CHECK(graph.CurvePoints().front().second < -10.0);                    // falls away below the first band

    graph.setToolTip("About this graph.");
    graph.resize(600, 220);
    QHelpEvent away(QEvent::ToolTip, QPoint(300, 2), QPoint(300, 2));     // nowhere near a band point
    QCoreApplication::sendEvent(&graph, &away);
    CHECK(QToolTip::text() == "About this graph.");
    QToolTip::hideText();
}
