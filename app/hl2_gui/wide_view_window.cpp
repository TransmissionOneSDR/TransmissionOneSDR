#include "wide_view_window.hpp"
#include "window_options_menu.hpp"
#include "theme.hpp"

#include <algorithm>
#include <cmath>

#include <QComboBox>
#include <QHBoxLayout>
#include <QHideEvent>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QTimer>
#include <QVBoxLayout>

#include "spectrum_widget.hpp"
#include "waterfall_3d_widget.hpp"
#include "waterfall_widget.hpp"
#include "window_placement.hpp"

namespace hl2::gui {

namespace {
constexpr int kColumns = 1600;    // points handed to the spectrum and waterfall
}  // namespace

/// The main screen's own spectrum and waterfall, so the colours, grid and background are the ones chosen for it.
class WideViewBoard : public QWidget {
public:
    explicit WideViewBoard(QWidget* parent) : QWidget(parent) {
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(2);
        _spectrum = new SpectrumWidget(this);
        _waterfall = new WaterfallWidget(this);
        _spectrum->setMinimumHeight(160);
        _waterfall->setMinimumHeight(160);
        _waterfall->SetAutoLevelEnabled(true, 0.0f);
        _spectrum->setToolTip("Click a signal to listen to it. The marked strip is what the main window shows.");
        _waterfall->setToolTip("The same 5 MHz over time, newest at the top. Turn the mouse wheel to tune.");
        layout->addWidget(_spectrum, 2);
        _stack = new QStackedWidget(this);   // the flat waterfall, or the 3D one when RX1 shows 3D
        _stack->addWidget(_waterfall);
        layout->addWidget(_stack, 3);
        connect(_spectrum, &SpectrumWidget::TuneRequested, this, [this](double across) {
            if (_spanHz <= 0 || !clicked) return;
            const double hz = From() + across * Shown();
            if (hz < 1000.0) return;
            // Broadcast FM sits on 100 kHz steps; elsewhere the nearest kHz.
            const double step = hz >= 87.5e6 && hz <= 108e6 ? 100e3 : 1e3;
            clicked(std::round(hz / step) * step / 1e6);
        });
        const auto wheel = [this](int steps, double stepHz) {
            if (clicked && _listeningMhz > 0) clicked(_listeningMhz + steps * stepHz / 1e6);
        };
        connect(_spectrum, &SpectrumWidget::FrequencyStepRequested, this, wheel);
        connect(_waterfall, &WaterfallWidget::FrequencyStepRequested, this, wheel);
    }
    std::function<void(double mhz)> clicked;
    std::function<void(Waterfall3DWidget&)> style3D;
    void SetLook(const WideViewLook& look) {
        _spectrum->SetPeakHoldEnabled(look.peakHold);
        _spectrum->SetNoiseFloorEnabled(look.noiseFloor);
        if (look.waterfallAgc != _waterfall->AutoLevelEnabled()) _waterfall->SetAutoLevelEnabled(look.waterfallAgc, 0.0f);
        _look = look;
        if (look.threeD && !_terrain) {   // made only when first wanted
            _terrain = new Waterfall3DWidget(_stack);
            _terrain->setMinimumHeight(160);
            _terrain->setToolTip("The same spectrum over time in 3D. To tune, click or use the mouse wheel on the spectrum above.");
            _stack->addWidget(_terrain);
        }
        if (_terrain && look.threeD && style3D) style3D(*_terrain);
        _stack->setCurrentWidget(look.threeD ? static_cast<QWidget*>(_terrain) : _waterfall);
        ApplyLevels();
    }
    void SetShownSpan(double hz) {   // 0: all of it
        _wanted = hz;
        ShowRange();
    }
    void SetListening(double mhz) {
        if (mhz == _listeningMhz) return;
        _listeningMhz = mhz;
        ShowRange();
    }
    void Add(double centreHz, double spanHz, const std::vector<float>& db) {
        if (db.size() < 16 || spanHz <= 0) return;
        _centreHz = centreHz;
        _spanHz = spanHz;
        ShowRange();
        // The strongest level in each column of what is on screen.
        const double perPoint = _spanHz / static_cast<double>(db.size() - 1), lowest = _centreHz - _spanHz / 2;
        std::vector<float> pixels(kColumns);
        const int last = static_cast<int>(db.size()) - 1;
        for (int x = 0; x < kColumns; ++x) {
            const double first = (From() + Shown() * x / kColumns - lowest) / perPoint;
            const int a = std::clamp(static_cast<int>(first), 0, last);
            const int b = std::clamp(static_cast<int>(first + Shown() / kColumns / perPoint), a, last);
            pixels[static_cast<std::size_t>(x)] = *std::max_element(db.begin() + a, db.begin() + b + 1);
        }
        // The noise floor: the level a fifth of the points lie under, followed slowly.
        std::vector<float> sorted = db;
        std::nth_element(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(sorted.size() / 5), sorted.end());
        const float floor = sorted[sorted.size() / 5] - 8.0f;
        _floor = _seen ? _floor + 0.1f * (floor - _floor) : floor;
        _seen = true;
        ApplyLevels();
        _spectrum->SetNoiseFloorLevel(_floor + 8.0f);
        _spectrum->SetPixels(pixels);
        _waterfall->PushRow(pixels);
        if (_terrain && _look.threeD) _terrain->PushRow(pixels);
    }
    void Clear() { _seen = false; }

private:
    /// The level scales follow the noise floor of the wide view, with the main screen's heights.
    void ApplyLevels() {
        if (!_seen) return;
        if (std::abs(_spectrum->MinDb() - _floor) > 1.0f || std::abs(_spectrum->MaxDb() - _spectrum->MinDb() - _look.spectrumRangeDb) > 0.5f)
            _spectrum->SetDbRange(_floor, _floor + _look.spectrumRangeDb);
        if (!_look.waterfallAgc && (std::abs(_waterfall->LowDb() - _floor) > 1.0f || std::abs(_waterfall->HighDb() - _waterfall->LowDb() - _look.waterfallRangeDb) > 0.5f))
            _waterfall->SetColorLevels(_floor, _floor + _look.waterfallRangeDb);
        if (_terrain && (std::abs(_terrain->MinDb() - _floor) > 1.0f || std::abs(_terrain->MaxDb() - _terrain->MinDb() - _look.spectrumRangeDb) > 0.5f)) _terrain->SetDbRange(_floor, _floor + _look.spectrumRangeDb);
    }
    [[nodiscard]] double Shown() const { return _wanted > 0 ? std::min(_wanted, _spanHz) : _spanHz; }
    /// The lowest frequency on screen. A narrower view is centred on what is being heard, kept inside what arrives.
    [[nodiscard]] double From() const {
        const double shown = Shown(), lowest = _centreHz - _spanHz / 2, highest = _centreHz + _spanHz / 2 - shown;
        const double want = _wanted > 0 ? _listeningMhz * 1e6 - shown / 2 : lowest;
        return std::clamp(want, lowest, std::max(lowest, highest));
    }
    void ShowRange() {
        if (_spanHz <= 0) return;
        _spectrum->SetFrequencyRange(From(), From() + Shown(), _listeningMhz * 1e6);
        _spectrum->SetRxFilterEdges(-96e3, 96e3, true);
    }

    SpectrumWidget* _spectrum = nullptr;
    WaterfallWidget* _waterfall = nullptr;
    Waterfall3DWidget* _terrain = nullptr;
    QStackedWidget* _stack = nullptr;
    WideViewLook _look;
    double _centreHz = 0, _spanHz = 0, _wanted = 0, _listeningMhz = 0;
    float _floor = -100.0f;
    bool _seen = false;
};

WideViewWindow::WideViewWindow(QWidget* parent, WideViewLink link) : QDialog(parent), _link(std::move(link)) {
    setWindowTitle("Wide Spectrum");
    auto* layout = new QVBoxLayout(this);
    auto* row = new QHBoxLayout();
    layout->addLayout(row);
    row->addWidget(new QLabel("Width", this));
    _span = new QComboBox(this);
    _span->addItem("5 MHz", 0.0);
    _span->addItem("2 MHz", 2e6);
    _span->addItem("1 MHz", 1e6);
    _span->addItem("500 kHz", 500e3);
    _span->setCurrentIndex(std::clamp(QSettings().value("wideView/span", 0).toInt(), 0, 3));
    _span->setToolTip("How much spectrum is on screen. The narrower views follow what you are listening to.");
    row->addWidget(_span);
    _state = new QLabel(this);
    row->addWidget(_state, 1);
    _board = new WideViewBoard(this);
    _board->clicked = [this](double mhz) {
        if (_link.tune) _link.tune(mhz);
    };
    _board->SetShownSpan(_span->currentData().toDouble());
    _board->style3D = _link.style3D;
    layout->addWidget(_board, 1);
    if (_link.addScope) {
        auto* scope = new QPushButton("Scope", this);
        scope->setAutoDefault(false);
        row->addWidget(scope);
        _link.addScope(layout, scope);
    }
    connect(_span, &QComboBox::currentIndexChanged, this, [this](int index) {
        QSettings().setValue("wideView/span", index);
        _board->SetShownSpan(_span->currentData().toDouble());
    });
    _timer = new QTimer(this);
    connect(_timer, &QTimer::timeout, this, &WideViewWindow::Tick);
    // The app's theme, in RX1's accent like the other panels, and the right-click menu.
    EnableWindowOptionsMenu(this, {true, {}, {}, true});
    MarkAsPanel(this);
    setStyleSheet(PanelStyleSheet());
    resize(1100, 620);
    RememberPlacement(this, "wideViewWindow/geometry");
}

void WideViewWindow::showEvent(QShowEvent* event) {
    QDialog::showEvent(event);
    _sinceAsked = 0;
    _timer->start(50);
    Tick();
}

void WideViewWindow::hideEvent(QHideEvent* event) {
    QDialog::hideEvent(event);
    _timer->stop();
    if (_link.want) _link.want(false);   // closed or minimised: the receiver goes back to its usual sampling
}

void WideViewWindow::Tick() {
    // Asked again each second, as a reconnect starts the receiver afresh.
    if (_sinceAsked-- <= 0) {
        _sinceAsked = 20;
        const bool there = _link.want && _link.want(true);
        _state->setText(there ? "Click a signal to listen to it." : "Connect to the SDRplay in the main window to see the wide view.");
        if (!there) _board->Clear();
        if (_link.look) _board->SetLook(_link.look());
    }
    _board->SetListening(_link.listeningMhz ? _link.listeningMhz() : 0.0);
    double centre = 0, span = 0;
    std::vector<float> db;
    if (_link.take && _link.take(centre, span, db)) _board->Add(centre, span, db);
}

} // namespace hl2::gui
