#include "second_receiver_window.hpp"

#include <QButtonGroup>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "hl2/audio/wasapi_player.hpp"
#include "hl2/kiwi/kiwi_protocol.hpp"
#include "hl2/sdrplay/receiver.hpp"
#include "kiwi_views.hpp"
#include "main_window.hpp"
#include "qrhi_waterfall_3d_widget.hpp"
#include "radio_constants.hpp"
#include "second_receiver_dsp.hpp"
#include "vfo_display.hpp"
#include "waterfall_3d_widget.hpp"

namespace hl2::gui {

namespace {
const char* const kModes[] = {"USB", "LSB", "CWU", "CWL", "AM", "FM", "WFM", "DIGU", "DIGL"};

struct SecondBand {
    const char* name;
    double mhz;
    const char* mode;
};
// The SDRplay covers 1 kHz to 2 GHz. As on RX1: the amateur bands in one row with menus for shortwave and VHF/UHF; the rest below.
constexpr SecondBand kAmateurBands[] = {{"2200m", 0.137500, "CWU"}, {"630m", 0.475700, "CWU"}, {"160m", 1.850, "LSB"},
    {"80m", 3.750, "LSB"}, {"60m", 5.357, "USB"}, {"40m", 7.074, "DIGU"}, {"30m", 10.136, "DIGU"}, {"20m", 14.074, "DIGU"},
    {"17m", 18.100, "DIGU"}, {"15m", 21.074, "DIGU"}, {"12m", 24.915, "DIGU"}, {"11m", 27.555, "USB"}, {"10m", 28.074, "DIGU"}};
constexpr SecondBand kVhfUhfBands[] = {{"6m", 50.313, "DIGU"}, {"4m", 70.154, "DIGU"}, {"2m", 144.300, "USB"},
    {"70cm", 432.200, "USB"}, {"23cm", 1296.200, "USB"}, {"PMR446", 446.00625, "FM"}};
constexpr SecondBand kOtherBands[] = {{"LW", 0.198, "AM"}, {"MW", 0.909, "AM"}, {"FM radio", 98.000, "WFM"},
    {"Air", 121.500, "AM"}, {"Marine", 156.800, "FM"}};

constexpr double kCwNoteHz = 500.0;   // the middle of the usual CW filter

QPushButton* SmallButton(const QString& text, const QString& tip, QWidget* parent) {
    auto* button = new QPushButton(text, parent);
    button->setToolTip(tip);
    button->setObjectName("modeQuickButton");   // the look of RX1's band and mode buttons
    button->setFocusPolicy(Qt::TabFocus);
    button->setMinimumWidth(30);
    return button;
}

hl2::wdsp::RxMode ModeFor(const QString& name) {
    using M = hl2::wdsp::RxMode;
    if (name == "LSB") return M::Lsb;
    if (name == "CWU") return M::CwU;
    if (name == "CWL") return M::CwL;
    if (name == "AM") return M::Am;
    if (name == "FM" || name == "WFM") return M::Fm;
    if (name == "DIGU") return M::DigU;
    if (name == "DIGL") return M::DigL;
    return M::Usb;
}

QSlider* Slider(int low, int high, int value, int width, const QString& tip, QWidget* parent) {
    auto* slider = new QSlider(Qt::Horizontal, parent);
    slider->setRange(low, high);
    slider->setValue(value);
    slider->setFixedWidth(width);
    slider->setToolTip(tip);
    return slider;
}
} // namespace

SecondReceiverWindow::SecondReceiverWindow(MainWindow* mainWindow, QWidget* parent) : QMainWindow(parent), _mainWindow(mainWindow) {
    setWindowTitle("Second receiver (SDRplay) - beta, untested");
    const QSettings settings;
    _mhz = std::clamp(settings.value("second/mhz", _mhz).toDouble(), 0.001, 2000.0);
    _modeName = settings.value("second/mode", _modeName).toString();
    _widthHz = settings.value("second/width/" + _modeName, 0).toInt();
    BuildUi();
    _draw = new QTimer(this);
    _draw->setInterval(66);
    connect(_draw, &QTimer::timeout, this, &SecondReceiverWindow::DrawSpectrum);
}

SecondReceiverWindow::~SecondReceiverWindow() { Stop("Stopped"); }

void SecondReceiverWindow::BuildUi() {
    QSettings settings;
    auto* central = new QWidget(this);
    central->setStyleSheet("QPushButton { padding-left: 4px; padding-right: 4px; } QPushButton:checked { background: #1f7f7b; color: white; border: 1px solid #3ad7d0; }");
    auto* main = new QVBoxLayout(central);

    auto* beta = new QLabel("BETA, UNTESTED: this has not been tried with real hardware. Testers needed: please report what works and what does not.", central);
    beta->setWordWrap(true);
    beta->setStyleSheet("color: #ffb84d; font-weight: bold;");
    main->addWidget(beta);

    const auto bandButton = [this, central](QHBoxLayout* row, const SecondBand& band) {
        auto* button = SmallButton(band.name, QString("Go to %1 MHz, %2.").arg(band.mhz, 0, 'f', 3).arg(band.mode), central);
        connect(button, &QPushButton::clicked, this, [this, band] { SetTuning(band.mhz, band.mode); });
        row->addWidget(button);
    };
    auto* amateurRow = new QHBoxLayout;
    amateurRow->addStretch(1);
    for (const SecondBand& band : kAmateurBands) bandButton(amateurRow, band);
    const auto menuButton = [central](QHBoxLayout* row, const QString& text, const QString& tip) {
        auto* button = SmallButton(text, tip, central);
        auto* menu = new QMenu(button);
        button->setMenu(menu);
        row->addWidget(button);
        return menu;
    };
    QMenu* shortwave = menuButton(amateurRow, "SW", "Shortwave broadcast bands, received in AM.");
    for (std::size_t i = 1; i < kSwlBands.size(); ++i) {   // [0] is long and medium wave, which have their own buttons
        const double mhz = kSwlBands[i].DefaultHz / 1e6;
        shortwave->addAction(kSwlBands[i].Name, this, [this, mhz] { SetTuning(mhz, "AM"); });
    }
    QMenu* vhfUhf = menuButton(amateurRow, "V/UHF", "VHF and UHF bands, and PMR446.");
    for (const SecondBand& band : kVhfUhfBands) vhfUhf->addAction(band.name, this, [this, band] { SetTuning(band.mhz, band.mode); });
    amateurRow->addStretch(1);
    main->addLayout(amateurRow);

    auto* bandRow = new QHBoxLayout;
    bandRow->addStretch(1);
    for (const SecondBand& band : kOtherBands) bandButton(bandRow, band);
    bandRow->addSpacing(32);
    _modes = new QButtonGroup(this);
    for (const char* mode : kModes) {
        auto* button = SmallButton(mode, QString("Receive %1.").arg(mode), central);
        button->setCheckable(true);
        button->setChecked(_modeName == mode);
        _modes->addButton(button);
        connect(button, &QPushButton::clicked, this, [this, mode] { SetTuning(_mhz, mode); });
        bandRow->addWidget(button);
    }
    bandRow->addStretch(1);
    main->addLayout(bandRow);

    auto* modeRow = new QHBoxLayout;
    modeRow->addStretch(1);
    modeRow->addWidget(new QLabel("Step", central));
    _step = new QComboBox(central);
    for (const auto& [text, hz] : {std::pair{"10 Hz", 10.0}, {"100 Hz", 100.0}, {"1 kHz", 1000.0}, {"5 kHz", 5000.0}, {"9 kHz", 9000.0}, {"25 kHz", 25000.0}, {"100 kHz", 100000.0}})
        _step->addItem(text, hz);
    _step->setCurrentIndex(std::clamp(settings.value("second/step", 1).toInt(), 0, _step->count() - 1));
    _step->setToolTip("How far the mouse wheel over the waterfall tunes.");
    connect(_step, &QComboBox::currentIndexChanged, this, [](int index) { QSettings().setValue("second/step", index); });
    modeRow->addWidget(_step);
    modeRow->addSpacing(16);
    modeRow->addWidget(new QLabel("Filter width", central));
    _width = Slider(100, 5800, 2400, 200, "How much of the signal you hear, remembered for each mode.", central);
    modeRow->addWidget(_width);
    _widthLabel = new QLabel(central);
    _widthLabel->setMinimumWidth(_widthLabel->fontMetrics().horizontalAdvance("12000 Hz"));
    modeRow->addWidget(_widthLabel);
    connect(_width, &QSlider::valueChanged, this, [this](int value) {
        _widthHz = value;
        QSettings().setValue("second/width/" + _modeName, value);
        Retune();
        ShowWidth();
    });
    _usual = SmallButton("Usual", "Back to the usual filter width for this mode.", central);
    auto* usual = _usual;
    connect(usual, &QPushButton::clicked, this, [this] {
        _widthHz = 0;
        QSettings().remove("second/width/" + _modeName);
        ShowWidth();
        Retune();
    });
    modeRow->addWidget(usual);
    modeRow->addSpacing(16);
    modeRow->addWidget(new QLabel("NNR", central));
    _nnr = new QComboBox(central);
    for (const auto& [text, mix] : {std::pair{"Off", 0.0}, {"Light", 0.5}, {"Medium", 0.75}, {"Strong", 0.9}, {"Full", 1.0}})
        _nnr->addItem(text, mix);
    _nnr->setToolTip("Noise reduction on this receiver's sound (RNNoise). Made for speech, so leave it off for CW and data.");
    connect(_nnr, &QComboBox::currentIndexChanged, this, &SecondReceiverWindow::SetNnr);
    _nnr->setCurrentIndex(std::clamp(settings.value("second/nnr", 0).toInt(), 0, _nnr->count() - 1));
    modeRow->addWidget(_nnr);
    modeRow->addSpacing(16);
    _signal = new KiwiSignalMeter(central);
    _signal->setToolTip("Signal strength in this receiver. It compares one signal with another; it is not a calibrated S meter.");
    modeRow->addWidget(_signal);
    modeRow->addStretch(1);
    main->addLayout(modeRow);

    _frequency = new VfoDisplayWidget(central);
    _frequency->SetOverlayStyle(true);
    _frequency->SetMaxHz(2.0e9);
    _frequency->SetFrequencyHz(_mhz * 1e6);
    _frequency->setToolTip("The frequency being heard. Click a digit's upper or lower half, or use the wheel, to change it.");
    connect(_frequency, &VfoDisplayWidget::FrequencyChangeRequested, this, [this](double hz) { SetTuning(hz / 1e6, _modeName); });

    _view = new KiwiSpectrumView(central);
    _view->SetReadout(_frequency);
    main->addWidget(_view, 1);
    connect(_view, &KiwiSpectrumView::TuneRequested, this, [this](double khz) { SetTuning(std::round(khz * 100.0) / 1e5, _modeName); });
    connect(_view, &KiwiSpectrumView::StepRequested, this, [this](int steps) { SetTuning(_mhz + steps * _step->currentData().toDouble() / 1e6, _modeName); });
    connect(_view, &KiwiSpectrumView::ZoomRequested, this, [this](int steps) { _zoom->setValue(_zoom->value() + 10 * steps); });
    connect(_view, &KiwiSpectrumView::RowDrawn, this, [this](const std::vector<float>& row, double floorDb) {
        if (!_holographic->isChecked()) return;
        // A new range recolours the whole 3D history, so only when the noise has really moved.
        if (std::abs(floorDb - _floor3d) > 3.0) {
            _floor3d = floorDb;
            const auto low = static_cast<float>(floorDb - 3.0), high = static_cast<float>(floorDb + 55.0);
            if (_openGl3d) _openGl3d->SetDbRange(low, high);
            if (_qrhi3d) _qrhi3d->SetDbRange(low, high);
        }
        if (_openGl3d) _openGl3d->PushRow(row);
        if (_qrhi3d) _qrhi3d->PushRow(row);
    });

    auto* viewRow = new QHBoxLayout;
    viewRow->addWidget(new QLabel("Zoom:", central));
    _zoom = Slider(0, 100, std::clamp(settings.value("second/zoom", 0).toInt(), 0, 100), 120, "Closer in to the middle of what the receiver covers. Ctrl+wheel does the same.", central);
    viewRow->addWidget(_zoom);
    viewRow->addWidget(new QLabel("Pan:", central));
    _pan = Slider(0, 100, 50, 120, "Moves the zoomed view along the band.", central);
    viewRow->addWidget(_pan);
    connect(_zoom, &QSlider::valueChanged, this, &SecondReceiverWindow::ApplyZoomPan);
    connect(_pan, &QSlider::valueChanged, this, &SecondReceiverWindow::ApplyZoomPan);
    const auto check = [&](const QString& text, const QString& key, bool initial, const QString& tip, auto apply) {
        auto* box = new QCheckBox(text, central);
        box->setToolTip(tip);
        connect(box, &QCheckBox::toggled, this, [key, apply](bool on) {
            QSettings().setValue(key, on);
            apply(on);
        });
        const bool on = settings.value(key, initial).toBool();
        box->setChecked(on);
        apply(on);
        viewRow->addWidget(box);
    };
    check("Waterfall AGC", "second/waterfallAgc", true, "Follows the noise to set the waterfall's colours. Off holds them where they are.",
          [this](bool on) { _view->SetWaterfallAgc(on); });
    check("Peak Hold", "second/peakHold", false, "Keeps a line at the strongest each part of the spectrum has been.",
          [this](bool on) { _view->SetPeakHold(on); });
    check("Show Noise Floor", "second/noiseFloor", false, "Draws the level of the band noise across the spectrum.",
          [this](bool on) { _view->SetNoiseFloorShown(on); });
    viewRow->addStretch(1);
    _holographic = SmallButton("Holographic", "Shows this waterfall as the see-through Holographic 3D view. Press again for the flat one.", central);
    _holographic->setCheckable(true);
    connect(_holographic, &QPushButton::toggled, this, &SecondReceiverWindow::SetHolographic);
    viewRow->addWidget(_holographic);
    main->addLayout(viewRow);

    auto* bottom = new QHBoxLayout;
    bottom->addWidget(new QLabel("AF volume", central));
    _volume = Slider(0, 100, settings.value("second/volume", 60).toInt(), 160, "Loudness of this receiver only.", central);
    connect(_volume, &QSlider::valueChanged, this, [this](int value) {
        QSettings().setValue("second/volume", value);
        std::lock_guard lock(_soundMutex);
        if (_player) _player->SetVolume(static_cast<float>(value) / 100.0f);
    });
    bottom->addWidget(_volume);
    bottom->addSpacing(16);
    bottom->addWidget(new QLabel("RF gain", central));
    _gain = Slider(-39, 0, std::clamp(settings.value("second/gain", 0).toInt(), -39, 0), 160, "Turn down (left) if strong signals overload the receiver.", central);
    connect(_gain, &QSlider::valueChanged, this, [this](int value) {
        QSettings().setValue("second/gain", value);
        if (_receiver) _receiver->SetAttenuationDb(-value);
    });
    bottom->addWidget(_gain);
    bottom->addSpacing(16);
    _status = new QLabel("Stopped", central);
    _status->setWordWrap(true);
    bottom->addWidget(_status, 1);
    _start = SmallButton("Start", "Starts or stops the SDRplay. It is silent while the radio transmits, but that does not protect it: "
                                  "keep its aerial well away from the transmitting one, or switched out.", central);
    bottom->addWidget(_start);
    connect(_start, &QPushButton::clicked, this, &SecondReceiverWindow::StartOrStop);
    main->addLayout(bottom);

    setCentralWidget(central);
    ShowWidth();
    _view->SetSpan(_mhz * 1000.0 - 96.0, _mhz * 1000.0 + 96.0, true);
    Retune();
    resize(1180, 720);
}

double SecondReceiverWindow::CentreHz() const {
    const double dial = _mhz * 1e6;
    return _modeName == "CWU" ? dial - kCwNoteHz : _modeName == "CWL" ? dial + kCwNoteHz : dial;
}

void SecondReceiverWindow::SetTuning(double mhz, const QString& mode) {
    _mhz = std::clamp(mhz, 0.001, 2000.0);
    if (mode != _modeName) {
        _modeName = mode;
        _widthHz = QSettings().value("second/width/" + mode, 0).toInt();
    }
    for (QAbstractButton* button : _modes->buttons()) {
        if (button->text() == mode) button->setChecked(true);
    }
    _frequency->SetFrequencyHz(_mhz * 1e6);
    ShowWidth();
    Retune();
}

void SecondReceiverWindow::Retune() {
    QSettings settings;
    settings.setValue("second/mhz", _mhz);
    settings.setValue("second/mode", _modeName);
    const bool wideFm = _modeName == "WFM";
    auto pass = hl2::kiwi::PassbandFor(wideFm ? QString("FM") : _modeName, wideFm ? 0 : _widthHz);
    const int aside = static_cast<int>(std::lround(CentreHz() - _mhz * 1e6));   // CW: the filter sits beside the receiver's tuning, on the dial
    _view->SetTuned(_mhz * 1000.0, wideFm ? -90000 : pass.low + aside, wideFm ? 90000 : pass.high + aside);   // the shaded part of the spectrum
    if (_dsp) {
        _dsp->SetMode(ModeFor(_modeName), pass.low, pass.high);
        _dsp->SetWideFm(wideFm);
    }
    if (_receiver) _receiver->SetFrequencyHz(static_cast<std::uint32_t>(CentreHz() + 0.5));
}

// The slider's range suits the mode; with nothing chosen it stands at the usual width.
void SecondReceiverWindow::ShowWidth() {
    const bool wideFm = _modeName == "WFM";   // broadcast FM has one width
    _width->setEnabled(!wideFm);
    _usual->setEnabled(!wideFm);
    if (wideFm) {
        _widthLabel->setText("Wide");
        return;
    }
    const bool cw = _modeName.startsWith("CW");
    const bool wide = _modeName == "AM" || _modeName == "FM";
    const auto pass = hl2::kiwi::PassbandFor(_modeName, _widthHz);
    const QSignalBlocker quiet(_width);
    _width->setRange(cw ? 50 : wide ? 200 : 100, cw ? 900 : wide ? 12000 : 5800);
    _width->setValue(pass.high - pass.low);
    _widthLabel->setText(QString("%1 Hz").arg(pass.high - pass.low));
}

void SecondReceiverWindow::SetNnr(int index) {
    QSettings().setValue("second/nnr", index);
    std::lock_guard lock(_soundMutex);
    _nnrMix = _nnr->currentData().toFloat();
    if (index == 0) _denoiser.Use(nullptr);
    else if (!_denoiserOn) _denoiser.Use(hl2::audio::MakeRnNoiseDenoiser());
    _denoiserOn = index != 0;
}

bool SecondReceiverWindow::Transmitting() const {
    return _radioTransmitting.load(std::memory_order_relaxed)
        || (_mainWindow && (_mainWindow->_pttEngaged.load(std::memory_order_relaxed) || _mainWindow->_cwTxActive.load(std::memory_order_relaxed)
                            || _mainWindow->_txFadingOut.load(std::memory_order_relaxed) || _mainWindow->_tuning.load(std::memory_order_relaxed)
                            || _mainWindow->_twoTone.load(std::memory_order_relaxed)));
}

void SecondReceiverWindow::StartOrStop() {
    if (_receiver) {
        Stop("Stopped");
        return;
    }
    const QSettings settings;
    hl2::sdrplay::Config config;   // the choices made for the SDRplay in Settings
    config.gainReductionDb = std::clamp(settings.value("radio/sdrplayGainReduction", config.gainReductionDb).toInt(), 20, 59);
    config.lnaState = std::clamp(settings.value("radio/sdrplayLnaState", config.lnaState).toInt(), 0, 9);
    config.antenna = std::clamp(settings.value("radio/sdrplayAntenna", 0).toInt(), 0, 2);
    config.biasTee = settings.value("radio/sdrplayBiasTee", false).toBool();
    config.ppm = std::clamp(settings.value("radio/sdrplayPpm", 0).toInt(), -200, 200);
    config.fmNotch = settings.value("radio/sdrplayFmNotch", false).toBool();
    config.dabNotch = settings.value("radio/sdrplayDabNotch", false).toBool();
    auto receiver = std::make_unique<hl2::sdrplay::Receiver>(config);
    std::string error;
    if (!receiver->Open(&error)) {
        _status->setText(QString::fromStdString(error));
        return;
    }
    try {
        _dsp = std::make_unique<SecondReceiverDsp>();
        auto player = std::make_unique<hl2::audio::WasapiPlayer>(48000, settings.value("audio/outputDeviceId").toString().toStdString(), false, 1, 250);
        player->SetClockMatching(true);
        player->SetVolume(static_cast<float>(_volume->value()) / 100.0f);
        std::lock_guard lock(_soundMutex);
        _player = std::move(player);
        _blend.Reset();
    } catch (const std::exception& e) {
        Stop(QString("No sound output: %1").arg(e.what()));
        return;
    }
    _receiver = std::move(receiver);
    Retune();
    ApplyZoomPan();
    _receiver->SetAttenuationDb(-_gain->value());
    const bool started = _receiver->Start([this](const std::vector<hl2::protocol2::IqSampleF>& samples) {
        _audio.clear();
        _dsp->Push(samples, _audio);
        if (_audio.empty()) return;
        std::lock_guard lock(_soundMutex);
        _dry = _audio;
        _denoiser.Process(_audio, _nnrMix > 0.0f);
        if (_nnrMix > 0.0f && _nnrMix < 1.0f) _blend.Apply(_dry, _audio, _nnrMix);
        else _blend.Reset();
        if (Transmitting()) std::fill(_audio.begin(), _audio.end(), 0.0f);
        if (_player) _player->Enqueue(_audio);
    }, &error);
    if (!started) {
        Stop(QString::fromStdString(error));
        return;
    }
    _start->setText("Stop");
    _status->setText("Receiving");
    _sinceSpectrum.start();
    _draw->start();
}

void SecondReceiverWindow::Stop(const QString& why) {
    if (_draw) _draw->stop();
    if (_receiver) _receiver->Stop();   // no more callbacks once this returns
    _receiver.reset();
    {
        std::lock_guard lock(_soundMutex);
        _player.reset();
    }
    _dsp.reset();
    _start->setText("Start");
    _signal->Clear();
    _view->Clear();
    _status->setText(why);
}

void SecondReceiverWindow::ApplyZoomPan() {
    QSettings().setValue("second/zoom", _zoom->value());
    if (_dsp) _dsp->SetZoomPan(_zoom->value() / 100.0, _pan->value() / 100.0);
    _view->Clear();
}

void SecondReceiverWindow::DrawSpectrum() {
    if (!_dsp) return;
    // Keying at the radio itself (its PTT or CW key) shows only in the session, which belongs to this thread.
    _radioTransmitting.store(_mainWindow && _mainWindow->_session && _mainWindow->_session->Transmitting(), std::memory_order_relaxed);
    std::vector<float> db;
    double low = 0.0, high = 0.0;
    if (!_dsp->Spectrum(db, low, high)) {
        if (_sinceSpectrum.elapsed() > 3000) _status->setText("Nothing is arriving from the SDRplay. Check its cable, then press Stop and Start.");
        return;
    }
    _sinceSpectrum.restart();
    const double centreKhz = CentreHz() / 1000.0;
    _view->SetSpan(centreKhz + low / 1000.0, centreKhz + high / 1000.0, true);
    _view->AddLine(db);
    _signal->SetDbm(_dsp->SignalDb());
    _status->setText(Transmitting() ? "Muted while transmitting" : "Receiving");
}

void SecondReceiverWindow::SetHolographic(bool on) {
    if (on && !_openGl3d && !_qrhi3d && _mainWindow) {
        if (_mainWindow->UsingDirect3D11GpuBackend()) {
            _qrhi3d = new QRhiWaterfall3DWidget(_view, _mainWindow->_gpuRendererBackend);
            _qrhi3d->SetMeshStyle(Waterfall3DMeshStyle::Holographic);
        } else {
            _openGl3d = new Waterfall3DWidget(_view);
            _openGl3d->SetMeshStyle(Waterfall3DMeshStyle::Holographic);
        }
        _floor3d = -1000.0;
    }
    QWidget* three = _openGl3d ? static_cast<QWidget*>(_openGl3d) : static_cast<QWidget*>(_qrhi3d);
    _view->SetLowerView(on ? three : nullptr);
}

void SecondReceiverWindow::closeEvent(QCloseEvent* event) {
    Stop("Stopped");   // a closed window must not go on playing
    QMainWindow::closeEvent(event);
}

} // namespace hl2::gui
