#include <QCheckBox>
#include <algorithm>
#include <cmath>
#include <vector>

#include <QApplication>
#include <QPushButton>
#include <catch2/catch_test_macros.hpp>

#include "audio_scope_widget.hpp"

using namespace hl2::gui;

namespace {
void EnsureScopeApp() {
    static int argc = 1;
    static char name[] = "audio_scope_tests";
    static char* argv[] = {name, nullptr};
    if (!QApplication::instance()) new QApplication(argc, argv);
}

std::vector<float> Tone(std::size_t count, float amplitude) {
    std::vector<float> out(count);
    for (std::size_t i = 0; i < count; ++i) out[i] = amplitude * std::sin(static_cast<float>(i) * 0.13f);
    return out;
}
} // namespace

TEST_CASE("the scope buffer keeps only the newest audio, and nothing while no scope is looking", "[scope]") {
    AudioScopeBuffer buffer(4);
    const std::vector<float> first{1.0f, 2.0f, 3.0f};
    buffer.Push(first);
    CHECK(buffer.Latest(10).empty());
    buffer.SetWanted(true);
    buffer.Push(first);
    buffer.Push(first);
    CHECK(buffer.Latest(10) == std::vector<float>{3.0f, 1.0f, 2.0f, 3.0f});
    CHECK(buffer.Latest(2) == std::vector<float>{2.0f, 3.0f});
    buffer.SetWanted(false);
    buffer.SetWanted(true);
    CHECK(buffer.Latest(10).empty());   // nothing stale comes back
}

TEST_CASE("the scope picture starts on a rising edge and keeps every peak", "[scope]") {
    const std::vector<float> samples{-1.0f, 1.0f, 1.0f, -1.0f, 1.0f, 1.0f, 1.0f, 1.0f};
    CHECK(ScopeTriggerStart(samples, 3) == 4);
    CHECK(ScopeTriggerStart(samples, 20) == 0);
    CHECK(ScopeTriggerStart(std::vector<float>(10, 0.5f), 4) == 6);   // no edge: the newest

    std::vector<float> spike(1000, 0.0f);
    spike[503] = -0.8f;
    float lowest = 0.0f;
    for (const ScopeColumn& column : ScopeColumns(spike, 10)) lowest = std::min(lowest, column.low);
    CHECK(lowest == -0.8f);
    CHECK(ScopeColumns({}, 10).empty());
}

TEST_CASE("the scope strip shows receive audio, then transmit audio, warns of clipping and freezes", "[scope]") {
    EnsureScopeApp();
    const auto rx = std::make_shared<AudioScopeBuffer>();
    const auto tx = std::make_shared<AudioScopeBuffer>();
    bool transmitting = false;
    AudioScopeWidget scope(nullptr, rx, tx, [&] { return transmitting; }, "Test");
    scope.resize(800, 150);
    CHECK_FALSE(rx->Wanted());
    scope.show();
    CHECK(rx->Wanted());
    CHECK(tx->Wanted());

    rx->Push(Tone(9000, 0.25f));
    tx->Push(Tone(9000, 1.0f));
    scope.Refresh();
    CHECK_FALSE(scope.ShowingTransmit());
    CHECK(static_cast<int>(scope.Shown().size()) == scope.WindowSamples());
    CHECK(ScopePeak(scope.Shown()) < 0.3f);
    CHECK_FALSE(scope.Clipped());

    transmitting = true;
    scope.Refresh();
    CHECK(scope.ShowingTransmit());
    CHECK(scope.Clipped());
    CHECK_FALSE(scope.grab().isNull());

    scope.FreezeButton()->setChecked(true);
    const std::vector<float> held = scope.Shown();
    transmitting = false;
    scope.Refresh();
    CHECK(scope.ShowingTransmit());
    CHECK(scope.Shown() == held);

    // Audio that stops is taken down, not left looking live.
    scope.FreezeButton()->setChecked(false);
    for (int i = 0; i < 20; ++i) scope.Refresh();
    CHECK(scope.Shown().empty());
    rx->Push(Tone(9000, 0.25f));
    scope.Refresh();
    CHECK_FALSE(scope.Shown().empty());

    scope.hide();
    CHECK_FALSE(rx->Wanted());
    CHECK_FALSE(tx->Wanted());
}

TEST_CASE("the audio spectrum finds a tone at its frequency and full scale reads 0 dB", "[scope]") {
    std::vector<float> tone(kScopeFftSize);
    const double hz = 128.0 * 48000.0 / static_cast<double>(kScopeFftSize);   // exactly on a step: 1500 Hz
    for (std::size_t i = 0; i < tone.size(); ++i) tone[i] = static_cast<float>(std::sin(6.283185307179586 * hz * static_cast<double>(i) / 48000.0));
    const std::vector<float> power = ScopeSpectrumPower(tone);
    REQUIRE(power.size() == kScopeFftSize / 2);
    CHECK(std::max_element(power.begin(), power.end()) - power.begin() == 128);
    CHECK(std::fabs(ScopePowerDb(power[128])) < 0.1f);
    CHECK(ScopePowerDb(power[600]) < -90.0f);
    CHECK(ScopeSpectrumPower(std::vector<float>(100, 0.0f)).empty());
}

TEST_CASE("the filter marks follow the sideband and the envelope figures follow the signal", "[scope]") {
    CHECK(ScopeAudioPassband(100.0, 2800.0) == std::pair<double, double>{100.0, 2800.0});
    CHECK(ScopeAudioPassband(-2800.0, -100.0) == std::pair<double, double>{100.0, 2800.0});
    CHECK(ScopeAudioPassband(-3000.0, 3000.0) == std::pair<double, double>{0.0, 3000.0});
    CHECK(std::fabs(ScopePeakToAverageDb(std::vector<float>(100, 0.7f))) < 0.01f);   // flat: limited as hard as it can be
    std::vector<float> peaky(100, 0.1f);
    peaky[3] = 1.0f;
    CHECK(ScopePeakToAverageDb(peaky) > 10.0f);
    CHECK(ScopePeakToAverageDb(std::vector<float>(100, 0.0f)) == 0.0f);
}

TEST_CASE("the scope strip switches views, and the TX envelope listens only while it is the view", "[scope]") {
    EnsureScopeApp();
    const auto rx = std::make_shared<AudioScopeBuffer>();
    const auto tx = std::make_shared<AudioScopeBuffer>();
    const auto envelope = std::make_shared<AudioScopeBuffer>();
    bool transmitting = false;
    AudioScopeWidget scope(nullptr, rx, tx, [&] { return transmitting; }, "ViewTest");
    scope.SetEnvelopeSource(envelope);
    scope.SetPassbandSource([](bool) { return std::pair<double, double>{100.0, 2800.0}; });
    scope.SetView(ScopeView::Waveform);
    scope.resize(900, 150);
    scope.show();
    CHECK_FALSE(envelope->Wanted());

    // Every long tip must be one Qt wraps, and each must open and close once.
    int tips = 0;
    for (const QWidget* child : scope.findChildren<QWidget*>()) {
        const QString tip = child->toolTip();
        if (tip.isEmpty()) continue;
        ++tips;
        CHECK(tip.startsWith("<qt>"));
        CHECK(tip.endsWith("</qt>"));
        CHECK(tip.count("</qt>") == 1);
    }
    CHECK(tips == 9);

    scope.SetView(ScopeView::Spectrum);
    rx->Push(Tone(9000, 0.5f));
    scope.Refresh();
    CHECK(scope.Spectrum().size() == kScopeFineFftSize / 2);
    CHECK_FALSE(scope.grab().isNull());

    scope.SetView(ScopeView::Envelope);
    CHECK(envelope->Wanted());
    CHECK(scope.Shown().empty());
    transmitting = true;
    envelope->Push(std::vector<float>(30000, 1.0f));
    scope.Refresh();
    CHECK_FALSE(scope.Shown().empty());
    CHECK_FALSE(scope.Clipped());   // full scale is normal after the limiter
    CHECK_FALSE(scope.grab().isNull());

    scope.SetView(ScopeView::Waveform);
    CHECK_FALSE(envelope->Wanted());
    scope.hide();
}

TEST_CASE("each audio spectrum style draws its own picture, and holds peaks", "[scope]") {
    EnsureScopeApp();
    const auto rx = std::make_shared<AudioScopeBuffer>();
    const auto make = [&] { return std::make_unique<AudioScopeWidget>(nullptr, rx, nullptr, nullptr, "StyleTest"); };
    auto scope = make();
    scope->SetStyle(SpectrumStyle::Classic);
    scope->SetView(ScopeView::Spectrum);
    scope->resize(900, 150);
    scope->show();
    rx->Push(Tone(9000, 0.5f));
    scope->Refresh();
    REQUIRE(scope->Peaks().size() == scope->Spectrum().size());
    const float loud = *std::max_element(scope->Peaks().begin(), scope->Peaks().end());

    std::vector<QImage> pictures;
    for (const auto style : {SpectrumStyle::Classic, SpectrumStyle::Glow, SpectrumStyle::Heat}) {
        scope->SetStyle(style);
        CHECK(scope->Style() == style);
        const QImage picture = scope->grab().toImage();
        for (const QImage& other : pictures) CHECK(picture != other);
        pictures.push_back(picture);
    }

    // The peak stays a moment after the sound goes quiet, then falls.
    rx->Push(std::vector<float>(9000, 0.0f));
    scope->Refresh();
    for (int i = 0; i < 10; ++i) {
        rx->Push(std::vector<float>(100, 0.0f));
        scope->Refresh();
    }
    CHECK(*std::max_element(scope->Peaks().begin(), scope->Peaks().end()) == loud);
    for (int i = 0; i < 80; ++i) {
        rx->Push(std::vector<float>(100, 0.0f));
        scope->Refresh();
    }
    CHECK(*std::max_element(scope->Peaks().begin(), scope->Peaks().end()) < loud - 30.0f);
}

TEST_CASE("the smooth glow line reaches each sharp peak and never overshoots", "[scope]") {
    const std::vector<QPointF> points{{0.0, 90.0}, {2.0, 90.0}, {4.0, 10.0}, {6.0, 90.0}, {8.0, 80.0}, {10.0, 20.0}};
    const QPainterPath curve = AudioScopeWidget::SmoothCurve(points);
    CHECK(curve.boundingRect().top() == 10.0);
    CHECK(curve.boundingRect().bottom() == 90.0);
    for (int i = 0; i <= 400; ++i) {
        const double y = curve.pointAtPercent(i / 400.0).y();
        CHECK(y >= 10.0 - 1e-6);
        CHECK(y <= 90.0 + 1e-6);
    }
    CHECK(AudioScopeWidget::SmoothCurve({}).isEmpty());
}

TEST_CASE("changing between receive and transmit clears the held peaks", "[scope]") {
    EnsureScopeApp();
    const auto rx = std::make_shared<AudioScopeBuffer>();
    const auto tx = std::make_shared<AudioScopeBuffer>();
    bool transmitting = false;
    AudioScopeWidget scope(nullptr, rx, tx, [&] { return transmitting; }, "SwitchTest");
    scope.SetView(ScopeView::Spectrum);
    scope.show();
    rx->Push(Tone(9000, 0.5f));
    scope.Refresh();
    CHECK(*std::max_element(scope.Peaks().begin(), scope.Peaks().end()) > -20.0f);
    tx->Push(std::vector<float>(9000, 0.0f));
    transmitting = true;
    scope.Refresh();
    CHECK(*std::max_element(scope.Peaks().begin(), scope.Peaks().end()) < -90.0f);
}

TEST_CASE("every spectrum style but the LED bars looks at the audio in fine steps", "[scope]") {
    EnsureScopeApp();
    const auto rx = std::make_shared<AudioScopeBuffer>();
    AudioScopeWidget scope(nullptr, rx, nullptr, nullptr, "FineTest");
    scope.SetView(ScopeView::Spectrum);
    scope.resize(900, 150);
    scope.show();
    rx->Push(Tone(16000, 0.5f));
    for (const SpectrumStyle style : {SpectrumStyle::Classic, SpectrumStyle::Glow, SpectrumStyle::Heat}) {
        scope.SetStyle(style);
        scope.Refresh();
        CHECK(scope.Spectrum().size() == kScopeFineFftSize / 2);
        CHECK_FALSE(scope.grab().isNull());
    }
}

TEST_CASE("each waveform style draws its own picture of the same audio", "[scope]") {
    EnsureScopeApp();
    const auto rx = std::make_shared<AudioScopeBuffer>();
    AudioScopeWidget scope(nullptr, rx, nullptr, nullptr, "WaveStyleTest");
    scope.SetView(ScopeView::Waveform);
    scope.resize(900, 150);
    scope.show();
    std::vector<QImage> pictures;
    for (const auto style : {WaveStyle::Classic, WaveStyle::Glow, WaveStyle::Bars, WaveStyle::Phosphor}) {
        scope.SetWaveformStyle(style);
        CHECK(scope.WaveformStyle() == style);
        CHECK_FALSE(scope.grab().isNull());   // nothing to draw yet
        rx->Push(Tone(48000, 0.5f));
        scope.Refresh();
        const QImage picture = scope.grab().toImage();
        for (const QImage& other : pictures) CHECK(picture != other);
        pictures.push_back(picture);
    }
}

TEST_CASE("the centred span puts the middle of the filter in the middle of the picture", "[scope]") {
    EnsureScopeApp();
    const auto rx = std::make_shared<AudioScopeBuffer>();
    AudioScopeWidget scope(nullptr, rx, nullptr, nullptr, "CentreTest");
    CHECK(scope.VisibleRange() == std::pair<double, double>{0.0, 5000.0});   // no filter to centre on
    std::pair<double, double> filter{300.0, 2700.0};
    scope.SetPassbandSource([&](bool) { return filter; });
    for (const auto& [low, high] : {std::pair{300.0, 2700.0}, std::pair{100.0, 2800.0}, std::pair{500.0, 900.0}, std::pair{40.0, 3000.0}}) {
        filter = {low, high};
        const auto [from, span] = scope.VisibleRange();
        CHECK(from >= 0.0);
        CHECK(from <= low);
        CHECK(from + span >= high);
        CHECK(std::fabs(from + span / 2.0 - (low + high) / 2.0) < 0.01);
    }
    filter = {0.0, 4000.0};
    CHECK(scope.VisibleRange() == std::pair<double, double>{0.0, 4000.0});
}

TEST_CASE("the audio spectrum's dB scale can be turned off, and stays off", "[scope]") {
    EnsureScopeApp();
    const auto rx = std::make_shared<AudioScopeBuffer>();
    AudioScopeWidget scope(nullptr, rx, nullptr, nullptr, "DbScaleTest");
    scope.SetView(ScopeView::Spectrum);
    scope.resize(900, 150);
    scope.show();
    rx->Push(Tone(9000, 0.5f));
    scope.Refresh();
    scope.DbScaleBox()->setChecked(true);
    const QImage with = scope.grab().toImage();
    scope.DbScaleBox()->setChecked(false);
    CHECK_FALSE(scope.DbScaleBox()->isHidden());
    CHECK(scope.grab().toImage() != with);
    scope.SetView(ScopeView::Waveform);
    CHECK(scope.DbScaleBox()->isHidden());
}
