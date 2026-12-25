#include "dab_window.hpp"
#include "theme.hpp"
#include "dab_view.hpp"
#include "dab_eq_panel.hpp"
#include "window_options_menu.hpp"
#include "window_placement.hpp"

#include <QCloseEvent>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QListWidget>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

namespace hl2::gui {

namespace {
// Band III channels, MHz.
struct Channel {
    const char* name;
    double mhz;
};
constexpr Channel kChannels[] = {
    {"5A", 174.928},  {"5B", 176.640},  {"5C", 178.352},  {"5D", 180.064},  {"6A", 181.936},  {"6B", 183.648},  {"6C", 185.360},
    {"6D", 187.072},  {"7A", 188.928},  {"7B", 190.640},  {"7C", 192.352},  {"7D", 194.064},  {"8A", 195.936},  {"8B", 197.648},
    {"8C", 199.360},  {"8D", 201.072},  {"9A", 202.928},  {"9B", 204.640},  {"9C", 206.352},  {"9D", 208.064},  {"10A", 209.936},
    {"10B", 211.648}, {"10C", 213.360}, {"10D", 215.072}, {"11A", 216.928}, {"11B", 218.640}, {"11C", 220.352}, {"11D", 222.064},
    {"12A", 223.936}, {"12B", 225.648}, {"12C", 227.360}, {"12D", 229.072}, {"13A", 230.784}, {"13B", 232.496}, {"13C", 234.208},
    {"13D", 235.776}, {"13E", 237.488}, {"13F", 239.200}};
// The UK national stations and Northern Ireland's (channel 12D), so there is something to click before any scan. A scan adds what it finds to these.
struct Preset { const char* name; double mhz; };
constexpr Preset kPresets[] = {
    {"BBC Radio 1", 225.648},       {"BBC Radio 1Xtra", 225.648},  {"BBC Radio 2", 225.648},      {"BBC Radio 3", 225.648},
    {"BBC Radio 4", 225.648},       {"BBC Radio 4 Extra", 225.648}, {"BBC Radio 5 Live", 225.648}, {"BBC Radio 6 Music", 225.648},
    {"BBC Asian Network", 225.648}, {"BBC World Service", 225.648}, {"Classic FM", 222.064},       {"talkSPORT", 222.064},
    {"Absolute Radio", 222.064},    {"LBC", 222.064},
    {"BBC Radio Ulster", 229.072},  {"Cool FM", 229.072},           {"Downtown Radio", 229.072},   {"U105", 229.072},
};

// Station names are padded and spaced differently from one place to another.
QString Plain(const QString& name) { return name.simplified().remove(' ').toLower(); }

} // namespace

DabWindow::DabWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle("DAB Radio (TESTING)");
    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);
    auto* row = new QHBoxLayout();
    _channel = new QComboBox(central);
    for (const auto& c : kChannels) _channel->addItem(QString("%1  (%2 MHz)").arg(c.name).arg(c.mhz, 0, 'f', 3), c.mhz);
    _channel->setCurrentIndex(std::max(0, _channel->findData(QSettings().value("dab/channelMhz", 225.648).toDouble())));
    _channel->setToolTip("The DAB channel to listen to. Try each one until stations appear.");
    _start = new QPushButton("Start", central);
    _start->setToolTip("Starts DAB on the SDRplay receiver. If the main window is connected to it, it is disconnected, and connected again when you press Stop.");
    _volume = new QSlider(Qt::Horizontal, central);
    _volume->setRange(0, 100);
    _volume->setValue(QSettings().value("dab/volume", 50).toInt());
    _gain = static_cast<float>(_volume->value()) / 100.0f;
    _volume->setToolTip("DAB volume.");
    row->addWidget(new QLabel("Channel", central));
    row->addWidget(_channel, 1);
    row->addWidget(_start);
    _scan = new QPushButton("Scan", central);
    _scan->setToolTip("Goes through every DAB channel and lists the stations found. Takes a few minutes; press again to stop early.");
    row->addWidget(_scan);
    row->addWidget(new QLabel("Volume", central));
    row->addWidget(_volume);
    layout->addLayout(row);
    _status = new QLabel("Stopped.", central);
    _status->setWordWrap(true);
    layout->addWidget(_status);
    _find = new QLineEdit(central);
    _find->setPlaceholderText("Find a station");
    _find->setClearButtonEnabled(true);
    _find->setToolTip("Shows only the stations whose name has this in it.");
    auto* eqButton = new QPushButton("Equaliser", central);
    eqButton->setCheckable(true);
    eqButton->setToolTip("Shows DAB Radio's own ten-band equaliser. It changes this sound only, not the radio's.");
    auto* second = new QHBoxLayout();
    second->addWidget(_find, 1);
    second->addWidget(eqButton);
    layout->addLayout(second);
    _eq.SetGains(DabEqSavedGains());
    auto* eqRow = new DabEqPanel(false, central);
    _services = new QListWidget(central);   // holds the stations; the board draws them
    _services->hide();
    _board = new DabBoard(central);
    _board->setToolTip("Click a station to hear it; scroll for more. Right-click to change the look or make it a HUD.");
    layout->addWidget(_board, 1);
    layout->addWidget(eqRow);   // along the bottom
    setCentralWidget(central);
    resize(900, 940);
    eqRow->setVisible(QSettings().value("dab/eqOpen", true).toBool());
    eqButton->setChecked(QSettings().value("dab/eqOpen", true).toBool());
    connect(eqButton, &QPushButton::toggled, this, [eqRow](bool on) {
        QSettings().setValue("dab/eqOpen", on);
        eqRow->setVisible(on);
    });
    RememberPlacement(this, "dabWindow/geometry");
    // The app's theme, in RX1's accent like the other panels, and the right-click menu.
    EnableWindowOptionsMenu(this, {true, {}, {}, true});
    MarkAsPanel(this);
    setStyleSheet(PanelStyleSheet());
    WindowOptionsSpec menu;
    menu.extra = [](QMenu& m) { AddDabLookActions(m); };
    EnableWindowOptionsMenu(_board, menu);
    OfferHudInOptionsMenu(_board, "dab");
    connect(_start, &QPushButton::clicked, this, &DabWindow::StartOrStop);
    connect(_channel, QOverload<int>::of(&QComboBox::activated), this, [this](int) {
        QSettings().setValue("dab/channelMhz", _channel->currentData().toDouble());
        _scanIndex = -1;
        _scan->setText("Scan");
        _wanted.clear();
        if (_radio) Tune(_channel->currentIndex());
    });
    connect(_volume, &QSlider::valueChanged, this, [this](int v) {
        QSettings().setValue("dab/volume", v);
        std::lock_guard lock(_playerMutex);
        _gain = static_cast<float>(v) / 100.0f;
        if (_player) _player->SetVolume(_gain);
    });
    connect(_scan, &QPushButton::clicked, this, &DabWindow::ToggleScan);
    const QVariantList saved = QSettings().value("dab/stations").toList();
    for (const Preset& preset : kPresets) AddStation(preset.name, preset.name, preset.mhz);
    for (const QVariant& entry : saved) {
        const QVariantList fields = entry.toList();
        if (fields.size() == 3) AddStation(fields[0].toString(), fields[1].toByteArray(), fields[2].toDouble());
    }
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &DabWindow::Refresh);
    timer->start(500);
    UpdateNow();
}

DabWindow::~DabWindow() {
    _showFrequency = nullptr;   // the main window is already coming apart when its child windows are destroyed
    Stop();
}

void DabWindow::GiveRadioBack() {
    if (std::exchange(_tookRadio, false) && _restoreRadio) _restoreRadio();
}

void DabWindow::closeEvent(QCloseEvent* event) {
    if (_takingRadio) {   // part way through starting: close it again in a moment
        event->ignore();
        return;
    }
    _scanIndex = -1;
    _scan->setText("Scan");
    Stop();
    GiveRadioBack();
    QMainWindow::closeEvent(event);
}

void DabWindow::StartOrStop() {
    if (_radio) {
        _scanIndex = -1;
        _scan->setText("Scan");
        _wanted.clear();
        Stop();
        GiveRadioBack();
        return;
    }
    if (!hl2::dab::Receiver::Available()) {
        _status->setText("This copy of the program was built without the DAB decoder.");
        return;
    }
    // Letting go of the radio can wait on a connect with events still running: a second click must not start another one.
    if (_takingRadio) return;
    _takingRadio = true;
    if (_releaseRadio && _releaseRadio()) _tookRadio = true;
    _takingRadio = false;
    const QSettings settings;
    hl2::sdrplay::Config config;
    config.wideband = true;
    // DAB sets its own gain (Refresh holds the level): the main receiver's figures are chosen for short wave, and its least
    // sensitive LNA setting left every DAB channel silent.
    config.gainReductionDb = 40;
    config.lnaState = 0;
    _attenuationDb = 0;
    _peak = 0.0f;
    config.antenna = std::clamp(settings.value("radio/sdrplayAntenna", 0).toInt(), 0, 2);
    config.biasTee = settings.value("radio/sdrplayBiasTee", false).toBool();
    config.ppm = std::clamp(settings.value("radio/sdrplayPpm", 0).toInt(), -200, 200);
    config.fmNotch = settings.value("radio/sdrplayFmNotch", false).toBool();
    config.dabNotch = settings.value("radio/sdrplayDabNotch", false).toBool();
    _outputDevice = settings.value("audio/outputDeviceId").toString().toStdString();   // the speaker chosen for the radio
    auto radio = std::make_unique<hl2::sdrplay::Receiver>(config);
    std::string error;
    if (!radio->Open(&error)) {
        _status->setText(QString::fromStdString(error));
        GiveRadioBack();
        return;
    }
    radio->SetFrequencyHz(static_cast<std::uint32_t>(_channel->currentData().toDouble() * 1e6 + 0.5));
    _dab = std::make_unique<hl2::dab::Receiver>();
    if (!_dab->Start([this](const std::int16_t* s, std::size_t n, int rate) { Play(s, n, rate); })) {
        _status->setText("The DAB decoder did not start.");
        _dab.reset();
        radio.reset();
        GiveRadioBack();
        return;
    }
    if (!radio->Start([this, dab = _dab.get()](const std::vector<hl2::protocol2::IqSampleF>& s) { { float top = _peak.load(); for (const auto& v : s) top = std::max(top, std::abs(v.i)); _peak = top; } dab->Push(s); }, &error)) {
        _status->setText(QString::fromStdString(error));
        _dab.reset();
        radio.reset();
        GiveRadioBack();
        return;
    }
    _radio = std::move(radio);
    _start->setText("Stop");
    _status->setText("Looking for a DAB signal...");
    if (_showFrequency) _showFrequency(_channel->currentData().toDouble() * 1e6);
}

void DabWindow::Stop() {
    _radio.reset();   // first: its thread pushes into the decoder
    _dab.reset();
    ForgetStation();
    _start->setText("Start");
    _status->setText("Stopped.");
    if (_showFrequency) _showFrequency(0.0);
}

void DabWindow::ForgetStation() {
    {
        std::lock_guard lock(_playerMutex);
        _player.reset();
        _playerRate = 0;
        _levels.clear();
    }
    _playing.clear();
    _lastText.clear();
    _earlier.clear();
    _picture = {};
    _pictureShown = nullptr;
    UpdateNow();
}

void DabWindow::Tune(int channelIndex) {
    _channel->setCurrentIndex(channelIndex);
    if (!_radio) {
        StartOrStop();
        return;
    }
    // Already running: move the receiver and start the decoder afresh. (Closing and reopening the SDRplay for every channel
    // made a scan crawl, and one failed reopen ended it early.)
    _dab->Stop();
    ForgetStation();
    const double hz = _channel->currentData().toDouble() * 1e6;
    _radio->SetFrequencyHz(static_cast<std::uint32_t>(hz + 0.5));
    QThread::msleep(200);   // let the last of the old channel arrive before the decoder starts listening
    if (!_dab->Start([this](const std::int16_t* s, std::size_t n, int rate) { Play(s, n, rate); })) {
        Stop();
        GiveRadioBack();
        _status->setText("The DAB decoder did not start.");
        return;
    }
    _status->setText("Looking for a DAB signal...");
    if (_showFrequency) _showFrequency(hz);
}

void DabWindow::AddStation(const QString& name, const QByteArray& service, double mhz) {
    for (int i = 0; i < _services->count(); ++i) {
        const auto* item = _services->item(i);
        if (Plain(QString::fromUtf8(item->data(Qt::UserRole).toByteArray())) == Plain(QString::fromUtf8(service)) && item->data(Qt::UserRole + 1).toDouble() == mhz) return;
    }
    const int channel = _channel->findData(mhz);
    auto* item = new QListWidgetItem(name + "   (" + _channel->itemText(channel).section(' ', 0, 0) + ")", _services);
    item->setData(Qt::UserRole, service);
    item->setData(Qt::UserRole + 1, mhz);
}

void DabWindow::SaveStations() const {
    QVariantList saved;
    for (int i = 0; i < _services->count(); ++i) {
        const auto* item = _services->item(i);
        saved.append(QVariant(QVariantList{item->text().section("   (", 0, 0), item->data(Qt::UserRole).toByteArray(), item->data(Qt::UserRole + 1).toDouble()}));
    }
    QSettings().setValue("dab/stations", saved);
}

void DabWindow::Play(const QListWidgetItem& item) {
    const double mhz = item.data(Qt::UserRole + 1).toDouble();
    const bool scanning = _scanIndex >= 0;
    _scanIndex = -1;
    _scan->setText("Scan");
    _wanted = item.data(Qt::UserRole).toByteArray();
    const int channel = _channel->findData(mhz);
    if (channel < 0) return;
    if (scanning || !_radio || channel != _channel->currentIndex()) {
        QSettings().setValue("dab/channelMhz", mhz);
        Tune(channel);   // Refresh selects the station once it appears
    }
}

void DabWindow::ToggleScan() {
    if (_scanIndex >= 0) {
        _scanIndex = -1;
        _scan->setText("Scan");
        Stop();
        GiveRadioBack();
        return;
    }
    _wanted.clear();
    _scanIndex = 0;
    _scanTicks = 0;
    _scan->setText("Stop scan");
    Tune(0);
    if (!_radio) {   // could not start: StartOrStop has said why
        _scanIndex = -1;
        _scan->setText("Scan");
        return;
    }
}

void DabWindow::ScanStep() {
    if (!_dab) return;
    const auto status = _dab->Snapshot();
    ++_scanTicks;
    const bool nothing = !status.synced && status.services.empty();
    if (_scanTicks < (nothing ? 14 : 24)) {   // 7 s for a signal to show, 12 s to collect its station names
        _status->setText(QString("Scanning %1 (%2 of %3). %4 stations in the list.")
                             .arg(_channel->currentText())
                             .arg(_scanIndex + 1)
                             .arg(_channel->count())
                             .arg(_services->count()));
        return;
    }
    SaveStations();
    _scanTicks = 0;
    if (++_scanIndex < _channel->count()) {
        Tune(_scanIndex);
        if (_radio) return;
        _scanIndex = -1;
        _scan->setText("Scan");
        return;   // Tune has said what went wrong
    }
    _scanIndex = -1;
    _scan->setText("Scan");
    Stop();
    GiveRadioBack();
    _status->setText(_services->count() ? QString("Scan finished: %1 stations in the list. Click one to listen.").arg(_services->count())
                                        : QString("Scan finished: no stations found. Check the aerial."));
}

void DabWindow::Refresh() {
    if (!_dab) return;
    if (_radio) {   // keep the level in the middle of the receiver's range, 3 dB at a time
        const float top = _peak.exchange(0.0f);
        const int before = _attenuationDb;
        if (top > 0.7f) _attenuationDb = std::min(_attenuationDb + 3, 19);
        else if (top > 0.0f && top < 0.15f) _attenuationDb = std::max(_attenuationDb - 3, -20);
        if (_attenuationDb != before) _radio->SetAttenuationDb(_attenuationDb);
    }
    const auto status = _dab->Snapshot();
    const int before = _services->count();
    for (const std::string& name : status.services)
        AddStation(QString::fromStdString(name).trimmed(), QByteArray::fromStdString(name), _channel->currentData().toDouble());
    if (_services->count() != before) SaveStations();
    if (!_wanted.isEmpty()) {
        for (const std::string& name : status.services)
            if (Plain(QString::fromStdString(name)) == Plain(QString::fromUtf8(_wanted)) && _dab->Select(name)) {
                _playing = QString::fromStdString(name).trimmed();
                _wanted.clear();
                _lastText.clear();
                _earlier.clear();
                _picture = {};
                _pictureShown = nullptr;
                break;
            }
    }
    if (_scanIndex >= 0) {
        ScanStep();
        return;
    }
    if (status.synced || !status.services.empty()) {
        _status->setText(QString("Signal found%1. Signal to noise %2 dB. %3 stations.")
                             .arg(status.ensemble.empty() ? QString() : ": " + QString::fromStdString(status.ensemble).trimmed())
                             .arg(status.snrDb)
                             .arg(status.services.size()));
    } else {
        _status->setText("Looking for a DAB signal...");
    }
    UpdateNow();
}

void DabWindow::UpdateNow() {
    _now = {};
    DabNowPlaying& now = _now;
    const int channel = _channel->currentIndex();
    now.channel = QString("Channel %1").arg(_channel->itemText(channel));
    now.station = _playing;
    if (_dab) {
        const auto status = _dab->Snapshot();
        now.ensemble = QString::fromStdString(status.ensemble).trimmed();
        if (status.synced) now.snrDb = status.snrDb;
        now.signalData = status.synced ? status.signalDataPercent : -1;
        if (!_playing.isEmpty()) {
            now.playing = true;
            now.genre = DabGenre(status.programType);
            now.bitRate = status.bitRate;
            now.dabPlus = status.dabPlus;
            now.stereo = status.stereo;
            now.sampleRate = status.sampleRate;
            now.audioFrames = status.audioPercent;
            const QString text = QString::fromStdString(status.label).trimmed();
            if (!text.isEmpty() && text != _lastText) {
                if (!_lastText.isEmpty()) {
                    _earlier.removeAll(_lastText);
                    _earlier.prepend(_lastText);
                    while (_earlier.size() > 8) _earlier.removeLast();
                }
                _lastText = text;
            }
            if (status.picture && status.picture.get() != _pictureShown) {
                _pictureShown = status.picture.get();
                QImage picture;
                if (picture.loadFromData(status.picture->data(), static_cast<int>(status.picture->size()))) _picture = picture;
            }
            now.text = _lastText;
            now.earlier = _earlier;
            now.picture = _picture;
        }
    }
}

DabBoardData DabWindow::BoardData() {
    DabBoardData data;
    data.now = _now;
    data.running = _radio != nullptr;
    data.status = _status->text();
    data.channelIndex = _channel->currentIndex();
    for (const auto& c : kChannels) data.channels.emplace_back(QString(c.name), c.mhz);
    const QString wanted = _find->text().trimmed();
    for (int i = 0; i < _services->count(); ++i) {
        const auto* item = _services->item(i);
        DabStation station;
        station.id = i;
        station.name = item->text().section("   (", 0, 0);
        if (!station.name.contains(wanted, Qt::CaseInsensitive)) continue;
        station.channel = item->text().section("   (", 1).remove(')');
        station.playing = !_playing.isEmpty() && item->data(Qt::UserRole + 1).toDouble() == _channel->currentData().toDouble()
            && Plain(station.name) == Plain(_playing);
        data.stations.push_back(std::move(station));
    }
    {
        std::lock_guard lock(_playerMutex);
        data.levels = _levels;
    }
    return data;
}

void DabWindow::SetEqGains(const std::array<int, DabEq::kBands>& db) {
    std::lock_guard lock(_playerMutex);
    _eq.SetGains(db);
}

std::vector<double> DabWindow::BandLevels() {
    _levelsAsked.store(50);   // go on measuring for the next 50 blocks
    std::lock_guard lock(_playerMutex);
    return _meter && _radio ? _meter->LevelsDb() : std::vector<double>(DabEq::kBands, -100.0);
}

void DabWindow::ChooseStation(int id) {
    if (const auto* item = _services->item(id)) Play(*item);
}

void DabWindow::Play(const std::int16_t* samples, std::size_t count, int rateHz) {
    std::vector<float> audio(count);
    for (std::size_t i = 0; i < count; ++i) audio[i] = static_cast<float>(samples[i]) / 32768.0f;
    std::lock_guard lock(_playerMutex);
    float peak = 0.0f;
    for (const float v : audio) peak = std::max(peak, std::abs(v));
    _levels.push_back(std::sqrt(peak));
    if (_levels.size() > 28) _levels.erase(_levels.begin());
    _eq.Process(audio, rateHz);
    if (rateHz > 0 && _levelsAsked.load() > 0 && _levelsAsked.fetch_sub(1) > 0) {   // only while an equaliser is moving
        if (!_meter || _meterRate != rateHz) {
            std::vector<double> bands;
            for (const double hz : DabEq::kHz) bands.push_back(std::min(hz, rateHz * 0.45));
            _meter = std::make_unique<hl2::audio::BandLevelMeter>(rateHz, bands);
            _meterRate = rateHz;
        }
        std::vector<float> mono(audio.size() / 2);
        for (std::size_t i = 0; i < mono.size(); ++i) mono[i] = 0.5f * (audio[2 * i] + audio[2 * i + 1]);
        _meter->Process(mono);
    }
    try {
        if (!_player || _playerRate != rateHz) {
            _player = std::make_unique<hl2::audio::WasapiPlayer>(rateHz, _outputDevice, false, 2);
            _player->SetVolume(_gain);
            _player->SetCushion(0.4);   // the decoder hands audio over in bursts: without a reserve it runs dry between them
            _playerRate = rateHz;
        }
        _player->EnqueueInterleaved(audio);
    } catch (const std::exception&) {
        _player.reset();   // no usable sound device: try again with the next block
    }
}

} // namespace hl2::gui
