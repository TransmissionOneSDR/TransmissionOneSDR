#include "kiwi_window.hpp"

#include "ft4_rx_controller.hpp"
#include "ft8_rx_controller.hpp"
#include "wspr_rx_controller.hpp"
#include "hl2/ft8/ft8_qso.hpp"

#include "kiwi_views.hpp"
#include "main_window.hpp"
#include "receiver_list.hpp"
#include "vfo_display.hpp"
#include "hl2/audio/wasapi_player.hpp"
#include "mp3_encoder.hpp"

#include <QButtonGroup>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPushButton>
#include <QStandardPaths>
#include <QFileInfo>
#include <QFile>
#include <QDir>
#include <QSettings>
#include <QSlider>
#include <QTimer>
#include <QUrl>
#include <QDateTime>
#include <QTimeZone>
#include <algorithm>
#include <cmath>

namespace hl2::gui {

namespace {
const char* Modes[] = {"USB", "LSB", "CWU", "CWL", "AM", "FM", "DIGU", "DIGL"};

struct KiwiBand {
    const char* name;
    double mhz;
    const char* mode;
};
constexpr KiwiBand Bands[] = {{"LW", 0.198, "AM"},   {"MW", 0.909, "AM"},    {"160", 1.850, "LSB"}, {"80", 3.750, "LSB"},
                          {"60", 5.354, "USB"},  {"40", 7.150, "LSB"},   {"30", 10.120, "CWU"}, {"20", 14.200, "USB"},
                          {"17", 18.130, "USB"}, {"15", 21.250, "USB"},  {"12", 24.950, "USB"}, {"10", 28.450, "USB"}};

QPushButton* SmallButton(const QString& text, const QString& tip, QWidget* parent) {
    auto* button = new QPushButton(text, parent);
    button->setToolTip(tip);
    button->setObjectName("modeQuickButton");   // the look of RX1's band and mode buttons
    button->setFocusPolicy(Qt::TabFocus);
    button->setMinimumWidth(30);
    return button;
}
} // namespace

KiwiWindow::KiwiWindow(MainWindow* mainWindow, QWidget* parent) : QMainWindow(parent), _mainWindow(mainWindow) {
    setWindowTitle("WebSDRs");
    BuildUi();

    connect(&_client, &hl2::kiwi::KiwiClient::SoundStarted, this, [this](int rate) {
        try {
            _player = std::make_unique<hl2::audio::WasapiPlayer>(48000, std::string(), false, 1, 250);
            _to48k = rate == 48000 ? nullptr : std::make_unique<hl2::freedv::Resampler>(rate, 48000);
        } catch (const std::exception& e) {
            Stop(QString("No sound output: %1").arg(e.what()));
            return;
        }
        _player->SetClockMatching(true);
        _player->SetVolume(static_cast<float>(_volume->value()) / 100.0f);
        _listening.start();
        _record->setEnabled(true);
        StartDecoder();
    });
    connect(&_client, &hl2::kiwi::KiwiClient::Sound, this, [this](const std::vector<float>& samples, double dbm, bool overload) {
        if (!_player) return;
        _sound.clear();
        if (_to48k) _to48k->Process(samples, _sound);
        else _sound = samples;
        const float mix = _nnr->currentData().toFloat();
        // Before noise reduction, which is made for speech and would damage weak signals.
        const int64_t heardAt = QDateTime::currentMSecsSinceEpoch() - kWebDecodeDelayMillis;
        if (_ft8) _ft8->PushAudio(_sound.data(), _sound.size(), heardAt);
        if (_ft4) _ft4->PushAudio(_sound.data(), _sound.size(), heardAt);
        if (_wspr) _wspr->PushAudio(_sound.data(), _sound.size(), heardAt);
        _dry = _sound;
        _denoiser.Process(_sound, mix > 0.0f);
        if (mix > 0.0f && mix < 1.0f) _blend.Apply(_dry, _sound, mix);
        else _blend.Reset();
        _player->Enqueue(_sound);
        _recorder.Push(_sound);
        _signal->SetDbm(dbm);
        const qint64 s = _listening.elapsed() / 1000;
        _status->setText(QString("Listening for %1:%2%3")
                             .arg(s / 60).arg(s % 60, 2, 10, QChar('0'))
                             .arg(overload ? " - the receiver is overloading" : ""));
    });
    connect(&_client, &hl2::kiwi::KiwiClient::BandwidthKnown, this, [this](double khz) {
        _topKhz = khz;
        _frequency->SetMaxHz(khz * 1000.0);
        UpdateView(true);
    });
    connect(&_client, &hl2::kiwi::KiwiClient::Waterfall, this, [this](const std::vector<float>& line) { _spectrum->AddLine(line); });
    connect(&_client, &hl2::kiwi::KiwiClient::Ended, this, [this](const QString& why) { Stop(why); });

    auto* follow = new QTimer(this);
    connect(follow, &QTimer::timeout, this, &KiwiWindow::FollowRx1);
    follow->start(300);
}

KiwiWindow::~KiwiWindow() {
    _client.Disconnect();
    _mp3Cancel = true;   // closing the program: an unfinished MP3 is dropped and its WAV stays
    _mp3Threads.clear();
    _retiring.clear();   // their callbacks use this window
}

void KiwiWindow::BuildUi() {
    const QSettings settings;
    _mhz = std::clamp(settings.value("kiwi/mhz", 14.074).toDouble(), 0.010, 30.0);
    _modeName = settings.value("kiwi/mode", "USB").toString();
    _view.zoom = std::clamp(settings.value("kiwi/zoom", 8).toInt(), 0, hl2::kiwi::MaxZoom);

    auto* central = new QWidget(this);
    central->setStyleSheet("QPushButton { padding-left: 4px; padding-right: 4px; } QPushButton:checked { background: #1f7f7b; color: white; border: 1px solid #3ad7d0; }");
    auto* row = new QHBoxLayout(central);

    // receivers, down the left
    auto* left = new QVBoxLayout;
    left->addWidget(new QLabel("Receivers", central));
    _list = new QListWidget(central);
    for (const QString& entry : settings.value("kiwi/receivers").toStringList()) {
        const QString address = entry.section('\t', 0, 0), name = entry.section('\t', 1);
        auto* item = new QListWidgetItem(name.isEmpty() ? address : name, _list);
        item->setData(Qt::UserRole, address);
        item->setToolTip(address);
    }
    _list->setToolTip("Your saved receivers. Double-click one to connect.");
    left->addWidget(_list, 1);
    auto* saveRow = new QHBoxLayout;
    auto* save = SmallButton("Save", "Saves the address below, under a name you choose.", central);
    auto* remove = SmallButton("Remove", "Removes the selected receiver from the list.", central);
    saveRow->addWidget(save);
    saveRow->addWidget(remove);
    left->addLayout(saveRow);
    auto* find = SmallButton("Find public receivers...",
                             "Gets the public list from sdr-list.xyz and puts the one you pick in the box below. Not every owner "
                             "lets a program like this connect, so some will not answer.", central);
    connect(find, &QPushButton::clicked, this, [this, find] {
        auto* network = new QNetworkAccessManager(this);
        QNetworkRequest request{QUrl(kReceiverListUrl)};
        request.setTransferTimeout(15000);
        find->setEnabled(false);
        _status->setText("Getting the receiver list...");
        QNetworkReply* reply = network->get(request);
        connect(reply, &QNetworkReply::finished, this, [this, find, network, reply] {
            network->deleteLater();
            find->setEnabled(true);
            if (!isVisible()) return;
            const auto receivers = reply->error() == QNetworkReply::NoError ? ParseReceiverList(reply->readAll()) : QList<PublicReceiver>();
            if (receivers.isEmpty()) {
                _status->setText("The receiver list could not be read. Try again later, or type an address.");
                return;
            }
            _status->setText(QString("%1 receivers listed.").arg(receivers.size()));
            QStringList lines;
            for (const auto& r : receivers)
                lines << QString("%1 - %2 (%3 of %4 listening) - %5").arg(r.name, r.country).arg(r.users).arg(r.maxUsers).arg(r.address);
            bool chosen = false;
            const QString line = QInputDialog::getItem(this, "Public receivers (sdr-list.xyz)", "Busiest first:", lines, 0, false, &chosen);
            const auto at = lines.indexOf(line);
            if (chosen && at >= 0) _address->setText(receivers[at].address);
        });
    });
    left->addWidget(find);
    _address = new QLineEdit(settings.value("kiwi/address").toString(), central);
    _address->setPlaceholderText("receiver.example.net:8073");
    _address->setToolTip("The receiver's address.");
    left->addWidget(_address);
    _password = new QLineEdit(central);
    _password->setEchoMode(QLineEdit::Password);
    _password->setPlaceholderText("Password, if it needs one");
    _password->setToolTip("Only for receivers that ask for one. It is sent unencrypted, as KiwiSDRs expect, and is not saved.");
    left->addWidget(_password);
    _connect = SmallButton("Connect", "Connects to the receiver, or disconnects. Please respect the owner's time limits.", central);
    _connect->setMinimumHeight(34);
    left->addWidget(_connect);
    auto* side = new QWidget(central);
    side->setLayout(left);
    side->setFixedWidth(230);
    left->setContentsMargins(0, 0, 0, 0);
    row->addWidget(side);

    auto* main = new QVBoxLayout;
    _frequency = new VfoDisplayWidget(central);
    _frequency->SetOverlayStyle(true);
    _frequency->SetMaxHz(_topKhz * 1000.0);
    _frequency->SetFrequencyHz(_mhz * 1e6);
    _frequency->setToolTip("The frequency being heard. Click a digit's upper or lower half, or use the wheel, to change it.");

    auto* bandRow = new QHBoxLayout;
    bandRow->addStretch(1);
    for (const KiwiBand& band : Bands) {
        auto* button = SmallButton(band.name, QString("Go to %1 MHz, %2.").arg(band.mhz, 0, 'f', 3).arg(band.mode), central);
        connect(button, &QPushButton::clicked, this, [this, band] {
            _follow->setChecked(false);
            SetTuning(band.mhz, band.mode);
            UpdateView(true);
        });
        bandRow->addWidget(button);
    }
    bandRow->addSpacing(32);
    _modes = new QButtonGroup(this);
    for (const char* mode : Modes) {
        auto* button = SmallButton(mode, QString("Receive %1.").arg(mode), central);
        button->setCheckable(true);
        button->setChecked(_modeName == mode);
        _modes->addButton(button);
        bandRow->addWidget(button);
    }
    bandRow->addStretch(1);
    main->addLayout(bandRow);

    auto* modeRow = new QHBoxLayout;   // the second row: how it is heard
    modeRow->addStretch(1);
    modeRow->addWidget(new QLabel("Step", central));
    _step = new QComboBox(central);
    for (const auto& [text, khz] : {std::pair{"10 Hz", 0.01}, {"100 Hz", 0.1}, {"1 kHz", 1.0}, {"5 kHz", 5.0}, {"9 kHz", 9.0}, {"10 kHz", 10.0}})
        _step->addItem(text, khz);
    _step->setCurrentIndex(std::clamp(settings.value("kiwi/step", 1).toInt(), 0, _step->count() - 1));
    _step->setToolTip("How far the mouse wheel over the waterfall tunes.");
    modeRow->addWidget(_step);
    _follow = new QCheckBox("Follow RX1", central);
    _follow->setToolTip("Keeps this receiver on RX1's frequency and mode. It never changes your radio.");
    modeRow->addWidget(_follow);
    modeRow->addWidget(new QLabel("Filter width", central));
    _width = new QSlider(Qt::Horizontal, central);
    _width->setFixedWidth(200);
    _width->setSingleStep(50);
    _width->setPageStep(200);
    _width->setTracking(false);   // the receiver is told when the handle is let go, not all along the way
    _width->setToolTip("How much of the signal you hear, remembered for each mode.");
    modeRow->addWidget(_width);
    _widthLabel = new QLabel(central);
    _widthLabel->setMinimumWidth(_widthLabel->fontMetrics().horizontalAdvance("11800 Hz"));
    modeRow->addWidget(_widthLabel);
    auto* usual = SmallButton("Usual", "Back to the usual filter width for this mode.", central);
    modeRow->addWidget(usual);
    connect(usual, &QPushButton::clicked, this, [this] {
        _widthHz = 0;
        QSettings().remove("kiwi/width/" + _modeName);
        ShowWidth();
        Retune();
    });
    _widthHz = settings.value("kiwi/width/" + _modeName, 0).toInt();
    ShowWidth();
    modeRow->addSpacing(16);
    modeRow->addWidget(new QLabel("NNR", central));
    _nnr = new QComboBox(central);
    for (const auto& [text, mix] : {std::pair{"Off", 0.0}, {"Light", 0.5}, {"Medium", 0.75}, {"Strong", 0.9}, {"Full", 1.0}})
        _nnr->addItem(text, mix);
    _nnr->setToolTip("Noise reduction on this receiver's sound (RNNoise). Light takes about 6 dB off the noise, Medium 12, "
                     "Strong 20 and Full all it can. Made for speech, so leave it off for CW and data.");
    connect(_nnr, &QComboBox::currentIndexChanged, this, [this](int index) {
        QSettings().setValue("kiwi/nnrLevel", index);
        if (index == 0) _denoiser.Use(nullptr);
        else if (!_denoiserOn) _denoiser.Use(hl2::audio::MakeRnNoiseDenoiser());
        _denoiserOn = index != 0;
    });
    _nnr->setCurrentIndex(std::clamp(settings.value("kiwi/nnrLevel", 0).toInt(), 0, _nnr->count() - 1));
    modeRow->addWidget(_nnr);
    modeRow->addSpacing(16);
    modeRow->addWidget(new QLabel("Decode", central));
    _decodeBox = new QComboBox(central);
    _decodeBox->addItems({"Off", "FT8", "FT4", "WSPR"});
    _decodeBox->setToolTip("Decode what this receiver hears. Choosing one tunes to that band's usual frequency in DIGU. The first "
                           "results come after a whole slot: 15 seconds for FT8, about 8 for FT4, 2 minutes for WSPR.");
    connect(_decodeBox, &QComboBox::currentIndexChanged, this, [this](int index) { SetDecodeMode(static_cast<WebDecodeMode>(index)); });
    modeRow->addWidget(_decodeBox);
    modeRow->addSpacing(16);
    _signal = new KiwiSignalMeter(central);
    modeRow->addWidget(_signal);
    modeRow->addStretch(1);
    main->addLayout(modeRow);

    _spectrum = new KiwiSpectrumView(central);
    _spectrum->SetReadout(_frequency);
    main->addWidget(_spectrum, 1);

    _decodePanel = new QWidget(central);
    auto* decodeColumn = new QVBoxLayout(_decodePanel);
    decodeColumn->setContentsMargins(0, 0, 0, 0);
    _decodes = new QListWidget(_decodePanel);
    _decodes->setFixedHeight(150);
    _decodes->setStyleSheet("font-family: Consolas, monospace;");
    _decodes->setToolTip("What this receiver is hearing: time (UTC), mode, signal to noise, frequency and message. "
                         "Stations that send a grid square are also shown on the 3D globe. Nothing here is answered, logged or reported to any website.");
    auto* clear = SmallButton("Clear", "Empty the list of decodes.", _decodePanel);
    connect(clear, &QPushButton::clicked, _decodes, &QListWidget::clear);
    decodeColumn->addWidget(_decodes);
    decodeColumn->addWidget(clear, 0, Qt::AlignRight);
    _decodePanel->setVisible(false);
    main->addWidget(_decodePanel);

    auto* bottom = new QHBoxLayout;
    bottom->addStretch(1);
    _zoom = new QSlider(Qt::Horizontal, central);
    _zoom->setRange(0, hl2::kiwi::MaxZoom);
    _zoom->setPageStep(1);
    _zoom->setValue(_view.zoom);
    _zoom->setFixedWidth(220);
    _zoom->setToolTip("How much of the band the spectrum and waterfall show: further right is closer in. Ctrl+wheel does the same.");
    _zoomLabel = new QLabel(central);
    bottom->addWidget(new QLabel("Zoom:", central));
    bottom->addWidget(_zoom);
    bottom->addWidget(_zoomLabel);
    bottom->addStretch(1);
    bottom->addWidget(new QLabel("Volume", central));
    _volume = new QSlider(Qt::Horizontal, central);
    _volume->setRange(0, 100);
    _volume->setValue(settings.value("kiwi/volume", 60).toInt());
    _volume->setFixedWidth(160);
    _volume->setToolTip("Loudness of this receiver only.");
    bottom->addWidget(_volume);
    bottom->addStretch(1);
    _record = SmallButton("Record", "Save what you hear from this receiver as a high quality MP3 in Documents, in the Transmission One SDR "
                                    "recordings folder. Press again to stop. The volume slider does not change the recording.", central);
    _record->setCheckable(true);
    _record->setEnabled(false);   // until sound arrives
    connect(_record, &QPushButton::toggled, this, &KiwiWindow::SetRecording);
    _recordLabel = new QLabel(central);
    bottom->addWidget(_record);
    bottom->addWidget(_recordLabel);
    auto* flush = new QTimer(this);
    connect(flush, &QTimer::timeout, this, [this] {
        if (!_record->isChecked()) return;
        _recorder.Flush();
        const int seconds = static_cast<int>(_recorder.Seconds());
        _recordLabel->setText(QString("Recording %1:%2").arg(seconds / 60).arg(seconds % 60, 2, 10, QChar('0')));
        if (!_recorder.Recording()) _record->setChecked(false);   // the 3-hour limit
    });
    flush->start(500);
    bottom->addStretch(1);
    main->addLayout(bottom);
    _status = new QLabel("Not connected", central);
    _status->setWordWrap(true);
    main->addWidget(_status);
    row->addLayout(main, 1);
    setCentralWidget(central);
    resize(1280, 760);

    connect(save, &QPushButton::clicked, this, [this] {
        const QString address = _address->text().trimmed();
        if (!hl2::kiwi::ParseAddress(address)) return;
        QListWidgetItem* item = nullptr;
        for (int i = 0; i < _list->count(); ++i)
            if (_list->item(i)->data(Qt::UserRole).toString() == address) item = _list->item(i);
        bool ok = false;
        const QString name = QInputDialog::getText(this, "Save receiver", "Name:", QLineEdit::Normal, item ? item->text() : address, &ok).trimmed();
        if (!ok) return;
        if (!item) item = new QListWidgetItem(_list);
        item->setText(name.isEmpty() ? address : name);
        item->setData(Qt::UserRole, address);
        item->setToolTip(address);
        SaveList();
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        delete _list->takeItem(_list->currentRow());
        SaveList();
    });
    connect(_list, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) { _address->setText(item->data(Qt::UserRole).toString()); });
    connect(_list, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        Stop("Not connected");
        _address->setText(item->data(Qt::UserRole).toString());
        ConnectOrDisconnect();
    });
    connect(_connect, &QPushButton::clicked, this, &KiwiWindow::ConnectOrDisconnect);
    connect(_address, &QLineEdit::returnPressed, this, [this] { if (!_client.IsOpen()) ConnectOrDisconnect(); });
    connect(_frequency, &VfoDisplayWidget::FrequencyChangeRequested, this, [this](double hz) {
        _follow->setChecked(false);
        SetTuning(hz / 1e6, _modeName);
    });
    connect(_modes, &QButtonGroup::buttonClicked, this, [this](QAbstractButton* button) {
        _follow->setChecked(false);
        SetTuning(_mhz, button->text());
    });
    connect(_spectrum, &KiwiSpectrumView::TuneRequested, this, [this](double khz) {
        _follow->setChecked(false);
        const double step = std::min(StepKhz(), 1.0);   // a click lands on a round figure
        SetTuning(std::round(khz / step) * step / 1000.0, _modeName);
    });
    connect(_spectrum, &KiwiSpectrumView::StepRequested, this, [this](int steps) {
        _follow->setChecked(false);
        SetTuning(_mhz + steps * StepKhz() / 1000.0, _modeName);
    });
    connect(_spectrum, &KiwiSpectrumView::ZoomRequested, this, [this](int steps) { SetZoom(_view.zoom + steps); });
    connect(_zoom, &QSlider::valueChanged, this, &KiwiWindow::SetZoom);
    connect(_step, &QComboBox::currentIndexChanged, this, [](int index) { QSettings().setValue("kiwi/step", index); });
    connect(_follow, &QCheckBox::toggled, this, &KiwiWindow::SetFollowing);
    _follow->setChecked(settings.value("kiwi/follow", false).toBool());
    connect(_width, &QSlider::sliderMoved, this, [this](int hz) { _widthLabel->setText(QString("%1 Hz").arg(hz)); });
    connect(_width, &QSlider::valueChanged, this, [this](int hz) {
        _widthHz = hz;
        _widthLabel->setText(QString("%1 Hz").arg(hz));
        QSettings().setValue("kiwi/width/" + _modeName, hz);
        Retune();
    });
    connect(_volume, &QSlider::valueChanged, this, [this](int value) {
        QSettings().setValue("kiwi/volume", value);
        if (_player) _player->SetVolume(static_cast<float>(value) / 100.0f);
    });
    UpdateView(true);
}

void KiwiWindow::ConnectOrDisconnect() {
    if (_client.IsOpen()) return Stop("Not connected");
    const auto address = hl2::kiwi::ParseAddress(_address->text());
    if (!address) {
        _status->setText("Type the receiver's address first, for example receiver.example.net:8073.");
        return;
    }
    QSettings().setValue("kiwi/address", _address->text().trimmed());
    FollowRx1();
    UpdateView(true);
    _status->setText("Connecting...");
    _connect->setText("Disconnect");
    _client.Connect(*address, _password->text(), CurrentTuning());
}

void KiwiWindow::Stop(const QString& why) {
    _client.Disconnect();
    _record->setChecked(false);
    _record->setEnabled(false);
    _player.reset();
    RetireDecoders();
    _connect->setText("Connect");
    _signal->Clear();
    _spectrum->Clear();
    _status->setText(why);
}

void KiwiWindow::SetRecording(bool on) {
    if (!on) {
        if (_recordPath.isEmpty()) return;
        const bool empty = _recorder.Seconds() < 1.0;
        _recorder.Stop();
        if (empty) QFile::remove(_recordPath);   // nothing worth keeping
        _recordLabel->setText(QString());
        _recordLabel->setToolTip(QString());
        if (!empty) SaveAsMp3(_recordPath);
        _recordPath.clear();
        return;
    }
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/Transmission One SDR recordings";
    QDir().mkpath(dir);
    const QString stem = QString("%1/websdr %2 %3Hz %4")
                             .arg(dir, QDateTime::currentDateTime().toString("yyyy-MM-dd HH-mm-ss"))
                             .arg(std::llround(_mhz * 1e6))
                             .arg(_modeName);
    QString path = stem + ".wav";
    for (int n = 2; (QFile::exists(path) || QFile::exists(path.chopped(4) + ".mp3")) && n < 100; ++n) path = stem + QString(" (%1).wav").arg(n);   // never replace one
    if (!_recorder.Start(std::filesystem::path(path.toStdWString()), 48000)) {
        _recordLabel->setText("Could not create the file");
        const QSignalBlocker quiet(_record);
        _record->setChecked(false);
        return;
    }
    _recordPath = path;
    _recordLabel->setText("Recording 0:00");
}

void KiwiWindow::SaveAsMp3(const QString& wavPath) {
    _recordLabel->setText("Saving MP3...");
    _mp3Threads.emplace_back([this, wavPath] {
        const QString mp3Path = wavPath.chopped(4) + ".mp3";
        std::string error;
        const bool ok = EncodeWavToMp3(std::filesystem::path(wavPath.toStdWString()), std::filesystem::path(mp3Path.toStdWString()),
                                       0 /* the best the encoder makes */, &error, &_mp3Cancel)
                        && QFileInfo(mp3Path).size() > 1000;
        if (_mp3Cancel) return;
        if (ok) QFile::remove(wavPath);
        QMetaObject::invokeMethod(this, [this, ok, mp3Path, wavPath, why = QString::fromStdString(error)] {
            if (_record->isChecked()) return;   // the label belongs to the next recording now
            const QString& kept = ok ? mp3Path : wavPath;
            _recordLabel->setText((ok ? "Saved " : "No MP3, WAV kept: ") + QFileInfo(kept).fileName());
            _recordLabel->setToolTip(QDir::toNativeSeparators(kept) + (ok ? QString() : "\n" + why));
        }, Qt::QueuedConnection);
    });
}

hl2::kiwi::Tuning KiwiWindow::CurrentTuning() const { return {_mhz * 1000.0, _modeName, _widthHz}; }

// The slider's range suits the mode; with nothing chosen it stands at the usual width.
void KiwiWindow::ShowWidth() {
    const bool cw = _modeName.startsWith("CW");
    const bool wide = _modeName == "AM" || _modeName == "SAM" || _modeName == "DSB" || _modeName == "DRM" || _modeName == "FM";
    const auto pass = hl2::kiwi::PassbandFor(_modeName, _widthHz);
    const QSignalBlocker quiet(_width);
    _width->setRange(cw ? 50 : wide ? 200 : 100, cw ? 900 : wide ? 11800 : 5800);
    _width->setValue(pass.high - pass.low);
    _widthLabel->setText(QString("%1 Hz").arg(pass.high - pass.low));
}

void KiwiWindow::SetDecodeMode(WebDecodeMode mode) {
    _decode = mode;
    _decodePanel->setVisible(mode != WebDecodeMode::Off);
    if (mode != WebDecodeMode::Off) {
        _follow->setChecked(false);
        const double dial = WebDecodeDialMhz(mode, _mhz);
        SetTuning(dial > 0.0 ? dial : _mhz, "DIGU");   // upper sideband, 100 to 3000 Hz
    }
    StartDecoder();
}

// A decode takes seconds and cannot be interrupted, so an old decoder is left to finish on its own thread, not waited for here.
void KiwiWindow::RetireDecoders() {
    const auto retire = [this](auto& decoder) {
        if (!decoder) return;
        decoder->SetDecodeCallback({});
        _retiring.emplace_back([old = std::move(decoder)]() mutable { old.reset(); });
    };
    retire(_ft8);
    retire(_ft4);
    retire(_wspr);
}

void KiwiWindow::StartDecoder() {
    RetireDecoders();
    _decodeDialMhz = _mhz;
    _tunedAtMillis = QDateTime::currentMSecsSinceEpoch();
    if (!_player) return;   // made when sound starts
    // The callbacks come on the decoder's own thread. The window outlives its decoders, retired ones included.
    if (_decode == WebDecodeMode::Ft8) {
        _ft8 = std::make_unique<Ft8RxController>(48000);
        _ft8->SetListenOnly();
        _ft8->SetTimeSearchWindow(kWebDecodeTimeWindowSeconds, 0.02);
        _ft8->SetDecodeCallback([this](std::vector<Ft8Decode> found) {
            QMetaObject::invokeMethod(this, [this, found = std::move(found)] {
                for (const auto& d : found)
                    AddDecode(d.slotEpochSeconds * 1000, "FT8", d.snrDb, d.toneHz, QString::fromStdString(hl2::ft8::FormatFt8Message(d.fields)),
                              QString::fromStdString(d.fields.call2), QString::fromStdString(d.fields.gridOrReport));
            }, Qt::QueuedConnection);
        });
    } else if (_decode == WebDecodeMode::Ft4) {
        _ft4 = std::make_unique<Ft4RxController>(48000);
        _ft4->SetListenOnly();
        _ft4->SetTimeSearchWindow(kWebDecodeTimeWindowSeconds, 0.012);
        _ft4->SetDecodeCallback([this](std::vector<Ft4Decode> found) {
            QMetaObject::invokeMethod(this, [this, found = std::move(found)] {
                for (const auto& d : found)
                    AddDecode(d.slotEpochMillis, "FT4", d.snrDb, d.toneHz, QString::fromStdString(hl2::ft8::FormatFt8Message(d.fields)),
                              QString::fromStdString(d.fields.call2), QString::fromStdString(d.fields.gridOrReport));
            }, Qt::QueuedConnection);
        });
    } else if (_decode == WebDecodeMode::Wspr) {
        _wspr = std::make_unique<WsprRxController>(48000);
        _wspr->SetTimeSearchWindow(kWebDecodeTimeWindowSeconds, 0.1);
        _wspr->SetDialFrequencyMhz(_mhz);
        _wspr->SetDecodeCallback([this](std::vector<WsprDecode> found) {
            QMetaObject::invokeMethod(this, [this, found = std::move(found)] {
                for (const auto& d : found) {
                    const auto& m = d.message;
                    QString text = QString::fromStdString(m.callsign);
                    if (!m.locator.empty()) text += "  " + QString::fromStdString(m.locator);
                    AddDecode(d.slotEpochSeconds * 1000, "WSPR", d.snrDb, d.toneHz, text + QString("  %1 dBm").arg(m.powerDbm),
                              QString::fromStdString(m.callsign), QString::fromStdString(m.locator));
                }
            }, Qt::QueuedConnection);
        });
    }
}

void KiwiWindow::AddDecode(int64_t slotStartMillis, const QString& mode, double snrDb, double toneHz, const QString& message,
                           const QString& call, const QString& locator) {
    if (!WebDecodeSlotIsCurrent(slotStartMillis, _tunedAtMillis)) return;   // heard on the frequency we have left
    const QString clock = QDateTime::fromMSecsSinceEpoch(slotStartMillis, QTimeZone::UTC).toString("hh:mm:ss");
    _decodes->addItem(WebDecodeLine(clock, mode, snrDb, _decodeDialMhz, toneHz, message));
    while (_decodes->count() > 500) delete _decodes->takeItem(0);
    _decodes->scrollToBottom();
    // "RR73" is a sign-off that happens to look like a grid square.
    if (_mainWindow && !call.isEmpty() && locator != "RR73") _mainWindow->PlotDigitalSpot(call, locator, mode);
}

double KiwiWindow::StepKhz() const { return _step->currentData().toDouble(); }

void KiwiWindow::SetTuning(double mhz, const QString& mode) {
    _mhz = std::clamp(mhz, 0.010, _topKhz / 1000.0);
    _modeName = mode;
    _widthHz = QSettings().value("kiwi/width/" + mode, 0).toInt();
    ShowWidth();
    for (QAbstractButton* button : _modes->buttons()) {
        if (button->text() == mode) button->setChecked(true);
    }
    _frequency->SetFrequencyHz(_mhz * 1e6);
    Retune();
}

void KiwiWindow::Retune() {
    QSettings settings;
    settings.setValue("kiwi/mhz", _mhz);
    settings.setValue("kiwi/mode", _modeName);
    _client.Tune(CurrentTuning());
    UpdateView(false);
    if (_decode != WebDecodeMode::Off && std::abs(_mhz - _decodeDialMhz) > 0.0000005) {
        _decodeDialMhz = _mhz;
        _tunedAtMillis = QDateTime::currentMSecsSinceEpoch();
        if (_wspr) _wspr->SetDialFrequencyMhz(_mhz);
    }
}

void KiwiWindow::SetZoom(int zoom) {
    _view.zoom = std::clamp(zoom, 0, hl2::kiwi::MaxZoom);
    {
        const QSignalBlocker quiet(_zoom);
        _zoom->setValue(_view.zoom);
    }
    QSettings().setValue("kiwi/zoom", _view.zoom);
    UpdateView(true);
}

// The view stays put while tuning inside it, so the signals do not slide about; near an edge it is centred again.
void KiwiWindow::UpdateView(bool recentre) {
    const double span = _topKhz / std::pow(2.0, _view.zoom);
    const double khz = _mhz * 1000.0;
    if (recentre || std::abs(khz - _view.centreKhz) > span * 0.45) _view.centreKhz = khz;
    _view.centreKhz = std::clamp(_view.centreKhz, span / 2.0, _topKhz - span / 2.0);
    _spectrum->SetSpan(_view.centreKhz - span / 2.0, _view.centreKhz + span / 2.0);
    const auto pass = hl2::kiwi::PassbandFor(_modeName, _widthHz);
    _spectrum->SetTuned(khz, pass.low, pass.high);
    _zoomLabel->setText(span >= 1000 ? QString("%1 MHz shown").arg(span / 1000.0, 0, 'f', 1) : QString("%1 kHz shown").arg(span, 0, 'f', span < 10 ? 1 : 0));
    _client.SetView(_view);
}

void KiwiWindow::SetFollowing(bool on) {
    QSettings().setValue("kiwi/follow", on);
    FollowRx1();
}

void KiwiWindow::FollowRx1() {
    if (!_follow->isChecked()) return;
    double mhz = _mainWindow->CurrentFrequencyMhz();
    QString mode = _mainWindow->CurrentRxModeName();
    if (mhz < 0.010 || mhz > _topKhz / 1000.0) mhz = _mhz;
    if (std::none_of(std::begin(Modes), std::end(Modes), [&](const char* m) { return mode == m; })) mode = _modeName;
    if (std::abs(mhz - _mhz) > 0.000005 || mode != _modeName) SetTuning(mhz, mode);
}

void KiwiWindow::SaveList() const {
    QStringList all;
    for (int i = 0; i < _list->count(); ++i) all << _list->item(i)->data(Qt::UserRole).toString() + '\t' + _list->item(i)->text();
    QSettings().setValue("kiwi/receivers", all);
}

void KiwiWindow::closeEvent(QCloseEvent* event) {
    Stop("Not connected");   // a closed window must not go on using someone's receiver
    QMainWindow::closeEvent(event);
}

} // namespace hl2::gui
