// The PureSignal graphs (design 2), drawn from a made-up two-tone signal. With HL2_PS_SHOTS=<folder> it also saves pictures of them.
#include <cmath>
#include <complex>
#include <random>
#include <vector>

#include <QApplication>
#include <QElapsedTimer>
#include <QLabel>
#include <QVBoxLayout>
#include <QPushButton>
#include <catch2/catch_test_macros.hpp>

#include "ps_amp_view.hpp"
#include "ps_graphs.hpp"
#include "ps_spectrum_view.hpp"
#include "ps_window.hpp"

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
// HL2_PS_FONT=<points> draws the graphs with that text size, to check they still fit.
void UseTestFont(QWidget& widget) {
    const int points = qEnvironmentVariableIntValue("HL2_PS_FONT");
    if (points <= 0) return;
    QFont font = widget.font();
    font.setPointSize(points);
    widget.setFont(font);
    for (auto* child : widget.findChildren<QWidget*>()) child->setFont(font);
}
void RunFor(int ms) {
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
}
// Two tones 1.9 kHz apart with third, fifth and seventh order products at the given levels (dB below a tone).
std::vector<std::complex<float>> TwoTone(double third, double fifth, double seventh) {
    std::mt19937 random(5);
    std::normal_distribution<float> noise(0.0f, 0.00002f);
    std::vector<std::complex<float>> out(8192 * 10);
    const struct { double hz, db; } parts[] = {{-950, 0},      {950, 0},      {-2850, third},   {2850, third - 1},
                                                {-4750, fifth}, {4750, fifth}, {-6650, seventh}, {6650, seventh}};
    for (size_t i = 0; i < out.size(); ++i) {
        std::complex<double> sum(0.0, 0.0);
        for (const auto& part : parts) {
            const double angle = 2.0 * 3.14159265358979323846 * part.hz * static_cast<double>(i) / 192000.0;
            sum += 0.2 * std::pow(10.0, part.db / 20.0) * std::complex<double>(std::cos(angle), std::sin(angle));
        }
        out[i] = std::complex<float>(sum) + std::complex<float>(noise(random), noise(random));
    }
    return out;
}
QPushButton* Button(QWidget& in, const char* text) {
    for (auto* button : in.findChildren<QPushButton*>())
        if (button->text() == text) return button;
    return nullptr;
}
void Shot(QWidget& widget, const char* name) {
    const QString folder = qEnvironmentVariable("HL2_PS_SHOTS");
    if (!folder.isEmpty()) widget.grab().save(folder + "/" + name + ".png");
}
}  // namespace

TEST_CASE("PureSignal graphs: only a trace held with the correction off is compared with the live one", "[psgraphs]") {
    EnsureApp();
    hl2::wdsp::PsSpectrum source;
    PsSpectrumView view;
    PsDistortionBars bars;
    bool applied = true;
    view.SetSource(&source);
    view.SetCorrectionAppliedProbe([&applied] { return applied; });
    QObject::connect(&view, &PsSpectrumView::reportsChanged, &bars, &PsDistortionBars::SetReports);
    UseTestFont(view);
    UseTestFont(bars);
    view.resize(view.minimumSizeHint().expandedTo({900, 420}));
    bars.resize(bars.minimumSizeHint().expandedTo({340, 300}));
    view.SetActive(true);
    const auto feed = [&source](const std::vector<std::complex<float>>& samples) {
        source.Clear();
        source.Push(samples.data(), samples.size());
        RunFor(400);
    };
    feed(TwoTone(-28, -43, -57));
    REQUIRE(Button(view, "Hold trace"));
    Button(view, "Hold trace")->click();   // with the correction on: no comparison
    CHECK_FALSE(view.Comparable());
    CHECK_FALSE(bars.ShowsHeld());

    applied = false;
    Button(view, "Hold trace")->click();   // held without correction
    applied = true;
    feed(TwoTone(-48, -60, -70));
    CHECK(view.Comparable());
    CHECK(bars.ShowsHeld());
    Shot(view, "spectrum");
    Shot(bars, "distortion");

    Button(view, "Clear hold")->click();
    CHECK_FALSE(view.Comparable());
    CHECK_FALSE(bars.ShowsHeld());
}

TEST_CASE("PureSignal graphs: the amplifier curves and the feedback meter draw", "[psgraphs]") {
    EnsureApp();
    PsAmpView amp;
    UseTestFont(amp);
    amp.resize(480, 320);
    hl2::wdsp::TxChannel::PureSignalDisplay data;
    std::mt19937 random(9);
    std::normal_distribution<double> noise(0.0, 0.012);
    for (int i = 0; i < 1500; ++i) {
        const double level = 0.03 + 0.97 * i / 1500.0, turn = (8.0 - 8.0 * level * level) * 3.14159265358979323846 / 180.0 + noise(random);
        data.level.push_back(level);
        data.gain.push_back(1.0 + 0.26 * level * level * level + noise(random));
        data.phaseCos.push_back(std::cos(turn));
        data.phaseSin.push_back(std::sin(turn));
    }
    for (int i = 0; i < 512; ++i) {
        const double level = i / 511.0;
        data.gainCurveLevel.push_back(level);
        data.gainCurve.push_back(1.0 + 0.26 * level * level * level);
        data.phaseCurveLevel.push_back(level);
        data.phaseCurveDeg.push_back(8.0 - 8.0 * level * level);
    }
    CHECK_FALSE(amp.HasData());
    amp.SetData(data);
    CHECK(amp.HasData());
    Shot(amp, "ampview");

    PsFeedbackMeter meter;
    UseTestFont(meter);
    meter.resize(900, meter.height());
    meter.SetState(true, true, 152, true, false);
    const QImage picture = meter.grab().toImage();
    const double scale = picture.devicePixelRatio();   // the picture is in screen pixels (125 % on some screens)
    const QColor marker = picture.pixelColor(static_cast<int>((8 + 152.0 / 256.0 * 884) * scale), static_cast<int>((meter.BarTop() + 4) * scale));
    CHECK(marker.red() > 200);
    CHECK(marker.green() > 200);
    Shot(meter, "meter");
}

TEST_CASE("PureSignal panel: its text and controls grow and shrink with it", "[psgraphs]") {
    EnsureApp();
    CHECK(PureSignalWindow::ContentScale({1340, 860}) == 1.0);
    CHECK(PureSignalWindow::ContentScale({2680, 860}) == 1.0);   // both sides count
    CHECK(PureSignalWindow::ContentScale({400, 300}) == 0.85);
    CHECK(PureSignalWindow::ContentScale({4000, 3000}) == 1.8);

    auto* controls = new QWidget;
    auto* column = new QVBoxLayout(controls);
    auto* label = new QLabel("PureSignal ON (correct my transmit signal)", controls);
    column->addWidget(label);
    auto* button = new QPushButton("Calibrate once", controls);
    column->addWidget(button);
    column->addStretch(1);
    auto* meter = new PsFeedbackMeter;
    auto* spectrum = new PsSpectrumView;
    auto* bars = new PsDistortionBars;
    auto* amp = new PsAmpView;
    PureSignalWindow window(controls, meter, spectrum, bars, amp, nullptr);
    const auto at = [&window, label](int width, int height, const char* name) {
        window.resize(width, height);
        window.show();
        RunFor(200);
        Shot(window, name);
        return label->fontMetrics().height();
    };
    const int small = at(1100, 740, "panel_small");
    const int meterSmall = meter->height();
    const int usual = at(1340, 860, "panel_usual");
    const int large = at(2048, 1100, "panel_large");
    CHECK(window.TextPixels() > 14);
    CHECK(small < usual);
    CHECK(usual < large);
    CHECK(button->fontMetrics().height() == large);
    CHECK(meter->height() > meterSmall);   // the drawn graphs follow the same text
    window.hide();
}
