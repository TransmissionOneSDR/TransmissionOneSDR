// The band plan strip under the SWR chart: which segments and digital frequencies it shows for a swept range.
#include <cmath>
#include <QApplication>
#include <QDir>
#include <QImage>
#include <QSettings>
#include <catch2/catch_test_macros.hpp>

#include "swr_mode_strip.hpp"
#include "swr_looks.hpp"
#include "swr_sweep_chart_widget.hpp"

using namespace hl2::gui;

TEST_CASE("The SWR strip shows the band plan segments of the swept range, cut to it", "[swrstrip]") {
    const auto segments = SwrStripSegments(BandPlanRegion::Iaru1, 14.0, 14.35);
    REQUIRE(segments.size() >= 3);
    CHECK(segments.front().startMhz == 14.0);
    CHECK(segments.front().mode == BandSegmentMode::Cw);
    CHECK(segments.back().stopMhz == 14.35);
    CHECK(segments.back().mode == BandSegmentMode::Phone);
    for (size_t i = 1; i < segments.size(); ++i) CHECK(segments[i].startMhz >= segments[i - 1].startMhz);   // in frequency order

    const auto part = SwrStripSegments(BandPlanRegion::Iaru1, 14.2, 14.3);   // part of the band: cut to the range
    REQUIRE_FALSE(part.empty());
    CHECK(part.front().startMhz == 14.2);
    CHECK(part.back().stopMhz == 14.3);
    CHECK(SwrStripSegments(BandPlanRegion::Iaru1, 15.0, 16.0).empty());   // between bands
}

TEST_CASE("The SWR strip marks the FT8, FT4 and WSPR frequencies inside the range", "[swrstrip]") {
    const auto marks = SwrStripMarks(14.0, 14.35);
    REQUIRE(marks.size() == 3);
    CHECK(std::string(marks[0].label) == "FT8");    // 14.074
    CHECK(std::string(marks[1].label) == "FT4");    // 14.080
    CHECK(std::string(marks[2].label) == "WSPR");   // 14.0956
    CHECK(SwrStripMarks(14.2, 14.3).empty());       // none in this slice
    CHECK(SwrStripMarks(50.0, 54.0).empty());       // not in the list
    CHECK(SwrStripMarks(28.0, 29.7).size() == 3);
}

TEST_CASE("The SWR chart draws the strip under the graph, and the right-click choice turns it off", "[swrstrip]") {
    static int argc = 1;
    static char name[] = "hl2_widget_tests";
    static char* argv[] = {name};
    if (!QApplication::instance()) new QApplication(argc, argv);
    QCoreApplication::setOrganizationName("hl2-swr-strip-test");
    QCoreApplication::setApplicationName("hl2-swr-strip-test");
    QSettings().clear();
    SwrSweepChartWidget chart;
    chart.resize(700, 260);
    chart.SetFrequencyRangeMhz(14.0, 14.35);
    for (int i = 0; i <= 35; ++i) chart.AddPoint(14.0 + i * 0.01, 1.2 + 0.001 * (i - 18) * (i - 18));
    // Where the SSB part of the 20 m plan is (14.10 to 14.35 MHz, about 70 % across): the plan's blue shows there, and nothing but the background without the strip.
    const auto stripPixelIsBlue = [&](const QImage& image) {
        const double scale = image.devicePixelRatio();   // a grab is in device pixels
        const QColor c = image.pixelColor(static_cast<int>(image.width() * 0.7), image.height() - static_cast<int>(std::lround((35 - 5) * scale)));
        return std::abs(c.red() - 48) < 14 && std::abs(c.green() - 95) < 14 && std::abs(c.blue() - 144) < 14;
    };
    SwrSweepChartWidget::SetBandStripOn(true);
    const QImage withStrip = chart.grab().toImage();
    CHECK(stripPixelIsBlue(withStrip));
    SwrSweepChartWidget::SetBandStripOn(false);
    CHECK_FALSE(stripPixelIsBlue(chart.grab().toImage()));
    SwrSweepChartWidget::SetBandStripOn(true);
    const QByteArray shot = qgetenv("HL2_TEST_SHOTS");
    if (!shot.isEmpty()) withStrip.save(QString::fromLocal8Bit(shot) + "/swr_strip.png");
    QSettings().clear();
}

TEST_CASE("In the colour strip look the band plan sits right under the frequency labels", "[swrstrip]") {
    static int argc = 1;
    static char name[] = "hl2_widget_tests";
    static char* argv[] = {name};
    if (!QApplication::instance()) new QApplication(argc, argv);
    QCoreApplication::setOrganizationName("hl2-swr-strip-test");
    QCoreApplication::setApplicationName("hl2-swr-strip-test");
    QSettings().clear();
    SaveSwrLook(1);
    SwrSweepChartWidget::SetBandStripOn(true);
    SwrSweepChartWidget chart;
    chart.resize(1000, 160);
    chart.SetFrequencyRangeMhz(28.0, 29.7);
    for (int i = 0; i <= 40; ++i) chart.AddPoint(28.0 + i * 0.0425, 1.2 + 0.0015 * (i - 30) * (i - 30));
    const QImage image = chart.grab().toImage();
    // The row of the plan's blue (the SSB part, 28.225 to 29.0 MHz: a third of the way across): find where it is, top to bottom.
    int firstRow = -1, lastRow = -1;
    const int x = static_cast<int>(image.width() * 0.3);
    for (int y = 0; y < image.height(); ++y) {
        const QColor c = image.pixelColor(x, y);
        if (std::abs(c.red() - 48) < 14 && std::abs(c.green() - 95) < 14 && std::abs(c.blue() - 144) < 14) {
            if (firstRow < 0) firstRow = y;
            lastRow = y;
        }
    }
    REQUIRE(firstRow >= 0);
    CHECK(firstRow < image.height() * 0.65);   // up under the frequency labels, not along the bottom edge
    CHECK(lastRow < image.height() - 8);
    const QByteArray shot = qgetenv("HL2_TEST_SHOTS");
    if (!shot.isEmpty()) image.save(QString::fromLocal8Bit(shot) + "/swr_strip_colour.png");
    SaveSwrLook(0);
    QSettings().clear();
}
