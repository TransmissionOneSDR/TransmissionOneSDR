#include "rig_window.hpp"

#include "vfo_display.hpp"

#include "hl2/audio/audio_devices.hpp"
#include "hl2/audio/wasapi_capture.hpp"
#include "hl2/audio/wasapi_player.hpp"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QCoreApplication>
#include <QFormLayout>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QSerialPort>
#include <QSerialPortInfo>
#include <QSettings>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>

namespace hl2::gui {

namespace {
constexpr int kPollMs = 250;
constexpr int kSilentMs = 3000;            // no answer for this long: the radio has gone
constexpr int kLongestOverMs = 180'000;    // transmit is taken back after this
constexpr int kAudioRate = 48000;

using hl2::rigs::Mode;
constexpr Mode kModes[] = {Mode::Lsb, Mode::Usb,  Mode::Cw,          Mode::CwReverse, Mode::Am,
                           Mode::Fm,  Mode::Rtty, Mode::RttyReverse, Mode::DataLsb,   Mode::DataUsb};

// A sound device is chosen by hand: guessing could send the microphone's sound to the speaker, or the wrong thing to the radio.
void Fill(QComboBox* combo, const std::vector<hl2::audio::AudioDeviceInfo>& devices, const QString& key) {
    const QString saved = QSettings().value(key).toString();
    combo->clear();
    combo->addItem("Not used", QString());
    for (const auto& device : devices) combo->addItem(QString::fromStdString(device.name), QString::fromStdString(device.id));
    const int at = combo->findData(saved);
    combo->setCurrentIndex(at > 0 ? at : 0);
}

std::string Device(const QComboBox* combo) { return combo->currentData().toString().toStdString(); }
}  // namespace

RigWindow::RigWindow(QWidget* parent) : QMainWindow(parent) {
    setWindowTitle("Yaesu / Icom radio (CAT) - beta, untested");
    const QSettings settings;
    auto* central = new QWidget(this);
    auto* column = new QVBoxLayout(central);
    auto* beta = new QLabel("BETA, UNTESTED: this has not been tried with real hardware. Testers needed: please report what works and what does not.", central);
    beta->setWordWrap(true);
    beta->setStyleSheet("color: #ffb84d; font-weight: bold;");
    column->addWidget(beta);
    auto* form = new QFormLayout;
    column->addLayout(form);

    _model = new QComboBox(central);
    for (const auto& model : hl2::rigs::Models()) _model->addItem(model.name);
    _model->setCurrentIndex(std::max(0, _model->findText(settings.value("rig/model").toString())));
    _model->setToolTip("The radio on the cable. These have not been proven on real radios yet: please report what does and does not work.");
    form->addRow("Radio:", _model);

    _portName = new QComboBox(central);
    _portName->setEditable(true);
    _portName->setToolTip("The radio's serial port. A Yaesu shows two: the CAT one is the \"Enhanced\" port.");
    form->addRow("Port:", _portName);
    auto* refresh = new QPushButton("Refresh ports and sound devices", central);
    refresh->setToolTip("Looks again for serial ports and sound devices, for a radio plugged in after this window opened.");
    form->addRow(refresh);

    _baud = new QComboBox(central);
    _baud->addItems({"4800", "9600", "19200", "38400", "57600", "115200"});
    _baud->setToolTip("Must match the CAT or CI-V speed set in the radio's menu.");
    form->addRow("Speed:", _baud);

    _address = new QSpinBox(central);
    _address->setRange(1, 223);
    _address->setDisplayIntegerBase(16);
    _address->setPrefix("0x");
    _address->setToolTip("Icom only: the radio's CI-V address, as its menu shows it.");
    form->addRow("CI-V address:", _address);

    _connect = new QPushButton("Connect", central);
    _connect->setToolTip("Connects to the radio, or disconnects.");
    form->addRow(_connect);

    _frequency = new VfoDisplayWidget(central);
    _frequency->SetMaxHz(static_cast<double>(hl2::rigs::kHighestHz));
    _frequency->setEnabled(false);
    column->addWidget(_frequency, 0, Qt::AlignHCenter);

    auto* radio = new QFormLayout;
    column->addLayout(radio);
    _mode = new QComboBox(central);
    for (const Mode mode : kModes) _mode->addItem(hl2::rigs::ModeName(mode));
    _mode->setEnabled(false);
    _mode->setToolTip("The radio's mode. DATA-L and DATA-U are its sound-card modes, for FT8 and the like.");
    radio->addRow("Mode:", _mode);
    _meter = new QProgressBar(central);
    _meter->setRange(0, 255);
    _meter->setTextVisible(false);
    _meter->setToolTip("The radio's own signal meter.");
    radio->addRow("Signal:", _meter);

    auto* sound = new QFormLayout;
    column->addLayout(sound);
    const auto soundRow = [&](const QString& label, const QString& tip) {
        auto* combo = new QComboBox(central);
        combo->setToolTip(tip);
        sound->addRow(label, combo);
        return combo;
    };
    _radioIn = soundRow("From the radio:", "The radio's USB sound device, as an input. What you hear. Takes effect on the next Connect.");
    _speakerChoice = soundRow("To your speaker:", "Where you listen. Takes effect on the next Connect.");
    _micChoice = soundRow("Your microphone:", "Your microphone. Only needed to talk. Takes effect on the next Connect.");
    _radioOut = soundRow("To the radio:", "The radio's USB sound device, as an output. Your voice goes here while you talk. Takes effect on the next Connect.");

    _allowTransmit = new QCheckBox("Allow transmit", central);
    _allowTransmit->setToolTip("Off each time the program starts. Check the radio's power and antenna, then tick it.");
    column->addWidget(_allowTransmit);
    _talk = new QPushButton("Hold to talk", central);
    _talk->setMinimumHeight(44);
    _talk->setEnabled(false);
    _talk->setAutoRepeat(false);
    _talk->setToolTip("Transmits while held down, for three minutes at most. Also set the radio to take its transmit audio from USB.");
    column->addWidget(_talk);

    _status = new QLabel("Not connected", central);
    _status->setWordWrap(true);
    _status->setTextFormat(Qt::PlainText);
    column->addWidget(_status);
    column->addStretch(1);
    setCentralWidget(central);
    resize(460, 640);

    _pollTimer = new QTimer(this);
    connect(_pollTimer, &QTimer::timeout, this, &RigWindow::Poll);
    _limitTimer = new QTimer(this);
    _limitTimer->setSingleShot(true);
    connect(_limitTimer, &QTimer::timeout, this, [this] {
        Key(false);
        _status->setText("Transmit stopped: three minutes is the limit.");
    });

    FillPorts();
    FillSoundDevices();
    ModelChanged();
    connect(_model, &QComboBox::currentIndexChanged, this, [this] {
        Disconnect("Not connected");
        _allowTransmit->setChecked(false);   // a different radio: check its power and antenna again
        QSettings().setValue("rig/model", _model->currentText());
        ModelChanged();
    });
    connect(refresh, &QPushButton::clicked, this, [this] {
        FillPorts();
        FillSoundDevices();
    });
    connect(_connect, &QPushButton::clicked, this, &RigWindow::ConnectOrDisconnect);
    connect(_frequency, &VfoDisplayWidget::FrequencyChangeRequested, this, [this](double hz) {
        if (!_port) return;
        const std::string command = hl2::rigs::FrequencyCommand(_family, _civ, static_cast<std::uint64_t>(std::max(0.0, hz)));
        if (command.empty()) return;
        _frequency->SetFrequencyHz(hz);   // the next step starts from here; the radio's answer corrects it
        Send(command);
    });
    connect(_mode, &QComboBox::activated, this, [this](int index) {
        if (!_port || index < 0) return;
        for (const auto& command : hl2::rigs::ModeCommands(_family, _civ, kModes[index])) Send(command);
    });
    connect(_allowTransmit, &QCheckBox::toggled, this, [this](bool allowed) {
        if (!allowed) Key(false);
        _talk->setEnabled(allowed && _port);
    });
    connect(_talk, &QPushButton::pressed, this, [this] { Key(true); });
    connect(_talk, &QPushButton::released, this, [this] { Key(false); });
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] { Disconnect("Not connected"); });
}

RigWindow::~RigWindow() { Disconnect("Not connected"); }

const hl2::rigs::Model& RigWindow::CurrentModel() const {
    return hl2::rigs::Models()[static_cast<std::size_t>(std::max(0, _model->currentIndex()))];
}

void RigWindow::ModelChanged() {
    const auto& model = CurrentModel();
    const QSettings settings;
    const QString prefix = QString("rig/%1/").arg(model.name);
    _baud->setCurrentText(settings.value(prefix + "baud", model.baud).toString());
    _address->setValue(settings.value(prefix + "civ", model.civAddress ? model.civAddress : 1).toInt());
    _address->setEnabled(model.family == hl2::rigs::Family::Icom);
}

void RigWindow::FillPorts() {
    const QString wanted = _portName->currentText().isEmpty() ? QSettings().value("rig/port").toString() : _portName->currentText();
    _portName->clear();
    for (const auto& info : QSerialPortInfo::availablePorts()) _portName->addItem(info.portName());
    _portName->setCurrentText(wanted);
}

void RigWindow::FillSoundDevices() {
    try {
        const auto inputs = hl2::audio::ListInputDevices();
        const auto outputs = hl2::audio::ListOutputDevices();
        Fill(_radioIn, inputs, "rig/radioIn");
        Fill(_micChoice, inputs, "rig/mic");
        Fill(_speakerChoice, outputs, "rig/speaker");
        Fill(_radioOut, outputs, "rig/radioOut");
    } catch (const std::exception& e) {
        _status->setText(QString("The sound devices could not be listed: %1").arg(e.what()));
    }
}

void RigWindow::ConnectOrDisconnect() {
    if (_port) Disconnect("Not connected");
    else Connect();
}

void RigWindow::Connect() {
    const QString name = _portName->currentText().trimmed();
    if (name.isEmpty()) {
        _status->setText("Choose the radio's port first.");
        return;
    }
    const auto& model = CurrentModel();
    auto port = std::make_unique<QSerialPort>();
    port->setPortName(name);
    port->setBaudRate(_baud->currentText().toInt());
    if (!port->open(QIODevice::ReadWrite)) {
        QString why = port->errorString();
#ifdef Q_OS_LINUX
        if (port->error() == QSerialPort::PermissionError) why += ". Add yourself to the dialout group (sudo adduser $USER dialout), then log in again";
#endif
        _status->setText(QString("Could not open %1: %2.").arg(name, why));
        return;
    }
    // Some radios can be set to transmit or key from these two lines.
    port->setDataTerminalReady(false);
    port->setRequestToSend(false);
    _port = std::move(port);
    _family = model.family;
    _civ = _address->value();
    _parser = std::make_unique<hl2::rigs::Parser>(_family, _civ);

    QSettings settings;
    settings.setValue("rig/port", name);
    settings.setValue(QString("rig/%1/baud").arg(model.name), _baud->currentText());
    if (_family == hl2::rigs::Family::Icom) settings.setValue(QString("rig/%1/civ").arg(model.name), _civ);

    connect(_port.get(), &QSerialPort::readyRead, this, &RigWindow::Read);
    connect(_port.get(), &QSerialPort::errorOccurred, this, [this](QSerialPort::SerialPortError error) {
        // Later, not from inside the port's own signal: disconnecting deletes the port.
        if (error != QSerialPort::NoError) QTimer::singleShot(0, this, [this] { Disconnect("The port failed. Check the cable, and the radio is not still transmitting."); });
    });
    _heard.invalidate();
    _unkeyed.invalidate();
    _plainMode = Mode::Usb;
    _data = false;
    _connect->setText("Disconnect");
    _status->setText("Waiting for the radio to answer...");
    StartSound();
    _pollTimer->start(kPollMs);
    Poll();
}

void RigWindow::Disconnect(const QString& why) {
    if (!_port) return;
    _pollTimer->stop();
    Key(false);
    _port->disconnect(this);
    _port->waitForBytesWritten(200);
    _port->close();
    _port.release()->deleteLater();
    StopSound();
    _parser.reset();
    _connect->setText("Connect");
    _frequency->setEnabled(false);
    _mode->setEnabled(false);
    _talk->setEnabled(false);
    _meter->setValue(0);
    _status->setText(why);
}

void RigWindow::StartSound() {
    _soundProblem.clear();
    QSettings settings;
    settings.setValue("rig/radioIn", _radioIn->currentData());
    settings.setValue("rig/radioOut", _radioOut->currentData());
    settings.setValue("rig/speaker", _speakerChoice->currentData());
    settings.setValue("rig/mic", _micChoice->currentData());
    try {
        if (_radioIn->currentIndex() > 0 && _speakerChoice->currentIndex() > 0) {
            _speaker = std::make_unique<hl2::audio::WasapiPlayer>(kAudioRate, Device(_speakerChoice), false, 1, 40);
            _speaker->SetClockMatching(true);
            _fromRadio = std::make_unique<hl2::audio::WasapiCapture>(kAudioRate, kAudioRate / 100, [this](std::span<const float> block) {
                if (!_keyed.load()) _speaker->Enqueue(block);
            }, Device(_radioIn), false, 20);
        }
        if (_micChoice->currentIndex() > 0 && _radioOut->currentIndex() > 0) {
            _toRadio = std::make_unique<hl2::audio::WasapiPlayer>(kAudioRate, Device(_radioOut), false, 1, 40);
            _toRadio->SetClockMatching(true);
            _microphone = std::make_unique<hl2::audio::WasapiCapture>(kAudioRate, kAudioRate / 100, [this](std::span<const float> block) {
                if (_keyed.load()) _toRadio->Enqueue(block);
            }, Device(_micChoice), false, 20);
        }
    } catch (const std::exception& e) {
        StopSound();
        _soundProblem = QString(" No sound: %1").arg(e.what());
    }
}

void RigWindow::StopSound() {
    _fromRadio.reset();
    _microphone.reset();
    _speaker.reset();
    _toRadio.reset();
}

void RigWindow::Send(const std::string& command) {
    if (_port && !command.empty()) _port->write(command.data(), static_cast<qint64>(command.size()));
}

void RigWindow::Poll() {
    if (!_port) return;
    if (_heard.isValid() && _heard.elapsed() > kSilentMs) {
        Disconnect("The radio stopped answering. Check it is not still transmitting.");
        return;
    }
    for (const auto& command : hl2::rigs::PollCommands(_family, _civ)) Send(command);
}

void RigWindow::Read() {
    if (!_port || !_parser) return;
    const QByteArray bytes = _port->readAll();
    for (const auto& update : _parser->Feed(std::string_view(bytes.constData(), static_cast<std::size_t>(bytes.size())))) {
        if (!_heard.isValid()) {
            _frequency->setEnabled(true);
            _mode->setEnabled(true);
            _talk->setEnabled(_allowTransmit->isChecked());
            _status->setText("Connected." + _soundProblem);
        }
        _heard.start();
        if (update.hz) _frequency->SetFrequencyHz(static_cast<double>(*update.hz));
        if (update.meter) _meter->setValue(*update.meter);
        if (update.data) _data = *update.data;
        if (update.mode) _plainMode = *update.mode;
        if (update.mode || update.data) {
            const Mode shown = _family == hl2::rigs::Family::Icom ? hl2::rigs::WithData(_plainMode, _data) : _plainMode;
            for (int i = 0; i < static_cast<int>(std::size(kModes)); ++i)
                if (kModes[i] == shown && !_mode->view()->isVisible()) _mode->setCurrentIndex(i);
        }
        // Asked to stop, and the radio still says it is transmitting for us: say it again.
        if (update.catTransmitting.value_or(false) && !_keyed.load() && _unkeyed.isValid() && _unkeyed.elapsed() > 300 && _unkeyed.elapsed() < 5000)
            Send(hl2::rigs::TransmitCommand(_family, _civ, false));
    }
}

void RigWindow::Key(bool on) {
    if (on) {
        // Never on a radio that has not answered.
        if (!_port || !_allowTransmit->isChecked() || !_heard.isValid() || _keyed.load()) return;
        _keyed.store(true);
        Send(hl2::rigs::TransmitCommand(_family, _civ, true));
        _limitTimer->start(kLongestOverMs);
        _status->setText(_microphone ? "Transmitting." : "Transmitting. No microphone is set up here, so use the radio's own.");
        return;
    }
    if (!_keyed.load()) return;
    _keyed.store(false);
    _limitTimer->stop();
    Send(hl2::rigs::TransmitCommand(_family, _civ, false));
    if (_port) _port->flush();
    _unkeyed.start();
    _status->setText("Connected.");
}

void RigWindow::closeEvent(QCloseEvent* event) {
    Disconnect("Not connected");
    _allowTransmit->setChecked(false);
    QMainWindow::closeEvent(event);
}

void RigWindow::changeEvent(QEvent* event) {
    // Held down and switched away from: the button may never say it was let go.
    if (event->type() == QEvent::ActivationChange && !isActiveWindow()) Key(false);
    QMainWindow::changeEvent(event);
}

}  // namespace hl2::gui
