// The TX microphone meter's over-level effect (2026-11-22): a marker at the level the TX Mic Wizard recommends, and a glow that comes on when a peak goes over it, is red when the peak is
// over the "too hot" level, fades out by itself and is cleared by a click.
#include <QApplication>
#include <QElapsedTimer>
#include <QImage>
#include <QMouseEvent>
#include <QPainter>
#include <limits>
#include <memory>
#include <catch2/catch_test_macros.hpp>

#include "hl2/audio/tx_mic_analysis.hpp"
#include "meter_widget.hpp"

using hl2::gui::MeterWidget;

namespace {
void EnsureApp() {
    if (QCoreApplication::instance()) return;
    static int argc = 1;
    static char arg0[] = "hl2_widget_tests";
    static char* argv[] = {arg0, nullptr};
    static QApplication app(argc, argv);
}

MeterWidget* MicMeter() {
    auto* m = new MeterWidget();
    m->SetLabel("Mic");
    m->SetRange(-30.0, 12.0);
    m->SetValueFormat("%.0f dB");
    m->SetStickyPeakMarker(true);
    m->SetPeakLimits(hl2::audio::kWizardRecommendedPeakDbfs, hl2::audio::kWizardTooHotPeakDbfs);
    m->resize(360, 70);
    return m;
}

// how much red-or-amber the picture has along its frame
int GlowPixels(MeterWidget& m) {
    const QImage image = m.grab().toImage();
    int count = 0;
    for (int x = 0; x < image.width(); ++x)
        for (const int y : {1, 2, 3, image.height() - 2, image.height() - 3, image.height() - 4}) {
            const QColor c = image.pixelColor(x, y);
            if (c.red() > 150 && c.green() < 190 && c.blue() < 90) ++count;
        }
    return count;
}
}  // namespace

TEST_CASE("the wizard's two mic levels are one number each, used by the meter", "[meter]") {
    CHECK(hl2::audio::kWizardRecommendedPeakDbfs == -6.0);
    CHECK(hl2::audio::kWizardTooHotPeakDbfs == -3.0);
    CHECK(hl2::audio::kWizardRecommendedPeakDbfs < hl2::audio::kWizardTooHotPeakDbfs);
}

TEST_CASE("the mic meter glows when a peak goes over the recommended level, red when too hot, and it fades", "[meter]") {
    EnsureApp();
    std::unique_ptr<MeterWidget> meter(MicMeter());
    meter->show();
    CHECK(meter->CurrentOver() == MeterWidget::OverLevel::None);
    const int quiet = GlowPixels(*meter);

    meter->FeedStickyPeak(-12.0);   // a good level: nothing
    CHECK(meter->CurrentOver() == MeterWidget::OverLevel::None);
    CHECK(GlowPixels(*meter) <= quiet + 4);

    meter->FeedStickyPeak(-5.0);   // over the recommended -6 dB
    CHECK(meter->CurrentOver() == MeterWidget::OverLevel::Over);
    CHECK(GlowPixels(*meter) > quiet + 40);   // the frame is lit
    meter->SetValue(-8.0);
    meter->FeedStickyPeak(-9.0);   // a smaller peak afterwards does not switch it off
    CHECK(meter->CurrentOver() == MeterWidget::OverLevel::Over);

    meter->FeedStickyPeak(-1.0);   // over the too-hot -3 dB: red
    CHECK(meter->CurrentOver() == MeterWidget::OverLevel::TooHot);
    meter->FeedStickyPeak(-5.0);   // (a red glow still showing is not turned down to amber)
    CHECK(meter->CurrentOver() == MeterWidget::OverLevel::TooHot);

    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 1700) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    CHECK(meter->CurrentOver() == MeterWidget::OverLevel::None);   // faded out by itself
    CHECK(GlowPixels(*meter) <= quiet + 4);
}

TEST_CASE("a click on the mic meter clears the glow, and a meter with no limits never glows", "[meter]") {
    EnsureApp();
    std::unique_ptr<MeterWidget> meter(MicMeter());
    meter->show();
    meter->FeedStickyPeak(-2.0);
    REQUIRE(meter->CurrentOver() == MeterWidget::OverLevel::TooHot);
    QMouseEvent press(QEvent::MouseButtonPress, QPointF(10, 10), meter->mapToGlobal(QPointF(10, 10)), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(meter.get(), &press);
    CHECK(meter->CurrentOver() == MeterWidget::OverLevel::None);

    meter->SetPeakLimits(std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::quiet_NaN());
    meter->FeedStickyPeak(5.0);
    CHECK(meter->CurrentOver() == MeterWidget::OverLevel::None);
}

// ---- Meter styles added 2026-11-22: arc gauges and the vintage CB meter in four lamp colours; the text size scale of the style sheet ----
#include "theme.hpp"

TEST_CASE("meter styles: arc and vintage CB styles are listed, draw, and move with the value", "[meter]") {
    EnsureApp();
    const QStringList styles = MeterWidget::AvailableStyles();
    for (const char* name : {"Arc", "Arc (Peak Hold)", "Vintage CB (Cream)", "Vintage CB (Amber)", "Vintage CB (Green)", "Vintage CB (Blue)", "Needle Dial A (Dark)", "Needle Dial B (Vintage)"}) CHECK(styles.contains(name));
    for (const QString& style : {QString("Arc"), QString("Arc (Peak Hold)"), QString("Vintage CB (Cream)"), QString("Vintage CB (Amber)"), QString("Vintage CB (Green)"), QString("Vintage CB (Blue)"),
                                 QString("Vintage CB (Cream, Peak Hold)"), QString("Needle Dial A (Dark)"), QString("Needle Dial B (Vintage)")}) {
        INFO(style.toStdString());
        MeterWidget meter;
        meter.SetLabel("S");
        meter.SetRange(-120.0, 0.0);
        meter.SetValueFormat("%.0f dB");
        meter.SetStyleOverride(style);
        meter.resize(300, 56);
        meter.SetStickyPeakMarker(true);
        meter.SetPeakLimits(-30.0, -10.0);
        meter.SetValue(-100.0);
        const QImage low = meter.grab().toImage();
        meter.SetValue(-20.0);
        meter.FeedStickyPeak(-5.0);
        const QImage high = meter.grab().toImage();
        CHECK_FALSE(low.isNull());
        CHECK(low != high);   // the needle or the arc moved
    }
    // the vintage lamp colours differ from one another
    MeterWidget cream, amber;
    for (MeterWidget* m : {&cream, &amber}) { m->SetRange(0, 1); m->resize(300, 56); m->SetValue(0.5); }
    cream.SetStyleOverride("Vintage CB (Cream)");
    amber.SetStyleOverride("Vintage CB (Amber)");
    CHECK(cream.grab().toImage() != amber.grab().toImage());
}

TEST_CASE("text size: font sizes of a style sheet are scaled by the chosen percentage", "[theme]") {
    using hl2::gui::ScaleStyleSheetFontSizes;
    const QString sheet = "QWidget { color: red; font-size: 14px; }\nQMenuBar { font-size:13px; }\nQLabel { font-weight: bold; }";
    CHECK(ScaleStyleSheetFontSizes(sheet, 100) == sheet);
    const QString bigger = ScaleStyleSheetFontSizes(sheet, 150);
    CHECK(bigger.contains("font-size: 21px"));
    CHECK(bigger.contains("font-size: 20px"));   // 13 * 1.5 = 19.5, rounded up
    CHECK(bigger.contains("font-weight: bold"));
    CHECK(ScaleStyleSheetFontSizes(sheet, 80).contains("font-size: 11px"));
    CHECK(ScaleStyleSheetFontSizes("x { font-size: 8px; }", 70).contains("font-size: 7px"));   // never smaller than 7 px
}

// Not run by default: HL2_METER_PNG_DIR=<folder> hl2_widget_tests "[.render]" writes a picture of every meter style, to look at.
TEST_CASE("meter styles: pictures of every style", "[.render]") {
    EnsureApp();
    const QString dir = qEnvironmentVariable("HL2_METER_PNG_DIR");
    if (dir.isEmpty()) return;
    const QStringList styles = MeterWidget::AvailableStyles();
    QImage sheet(620, 70 * ((styles.size() + 1) / 2), QImage::Format_ARGB32);
    sheet.fill(QColor(11, 12, 15));
    QPainter painter(&sheet);
    for (int i = 0; i < styles.size(); ++i) {
        MeterWidget meter;
        meter.SetLabel(styles[i]);
        meter.SetRange(-120.0, 0.0);
        meter.SetValueFormat("%.0f dBm");
        meter.SetStyleOverride(styles[i]);
        meter.resize(300, 66);
        meter.SetValue(-48.0);
        painter.drawImage(10 + (i % 2) * 305, (i / 2) * 70 + 2, meter.grab().toImage());
    }
    painter.end();
    sheet.save(dir + "/meter_styles.png");
}

TEST_CASE("each interface style changes the window colour without repainting menus and tables with it", "[style]") {
    EnsureApp();
    const QString base = QStringLiteral("QWidget { background: #0b0c0f; color: #e8e8ea; }\nQMenu { background: #17191d; }\n");
    CHECK(hl2::gui::ApplyInterfaceStyle(base, "flat") == base);
    CHECK(hl2::gui::ApplyInterfaceStyle(base, "nonsense") == base);
    for (const auto& style : hl2::gui::kInterfaceStyles) {
        const QString sheet = hl2::gui::ApplyInterfaceStyle(base, style.id);
        CHECK(sheet.startsWith(QStringLiteral("QWidget { background: %1;").arg(style.background)));
        CHECK(sheet.count(QStringLiteral("\nQWidget {")) == 0);
        const QString seeThrough = hl2::gui::AddPanelGradient(sheet, "qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #000000, stop:1 #111111)", "QDialog");
        CHECK(seeThrough.startsWith("QWidget { background: transparent;"));
    }
}

// 2026-12-21: the two needle dials, as an S meter (S scale and the inner dBm scale), at a small and a tall size; the needle and the held peak move.
TEST_CASE("meter styles: the needle dials draw an S meter and move with the value", "[meter]") {
    EnsureApp();
    for (const QString& style : {QString("Needle Dial A (Dark)"), QString("Needle Dial B (Vintage)")}) {
        for (const QSize size : {QSize(220, 54), QSize(300, 140)}) {
            INFO(style.toStdString() << " " << size.width() << "x" << size.height());
            MeterWidget meter;
            meter.SetKind(hl2::gui::MeterKind::Signal);
            meter.SetLabel("S");
            meter.SetRange(-127.0, -33.0);
            meter.SetStyleOverride(style);
            meter.resize(size);
            meter.SetValue(-110.0);
            const QImage low = meter.grab().toImage();
            meter.SetValue(-85.0);
            const QImage mid = meter.grab().toImage();
            CHECK_FALSE(low.isNull());
            CHECK(low != mid);
        }
    }
}
