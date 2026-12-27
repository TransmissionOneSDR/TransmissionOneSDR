#include "window_placement.hpp"
#include "window_options_menu.hpp"
#include "go_live_window.hpp"

#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QDateTime>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTimer>
#include <QVBoxLayout>

#include "app_window_capture.hpp"
#include "live_streamer.hpp"
#include "main_window.hpp"
#include "settings_persist.hpp"
#include "theme.hpp"

namespace hl2::gui {

namespace {

constexpr const char* kYouTubeServer = "rtmps://a.rtmps.youtube.com:443/live2";

struct SizeChoice {
    const char* label;
    int width;
    int height;
    int kbps;   // a sensible starting bitrate for that size
};
constexpr SizeChoice kSizes[] = {{"1280 x 720 (HD)", 1280, 720, 4500}, {"1920 x 1080 (Full HD)", 1920, 1080, 8000}, {"854 x 480", 854, 480, 2000}, {"2560 x 1440 (2K)", 2560, 1440, 10000}, {"3840 x 2160 (4K)", 3840, 2160, 20000}};

} // namespace

GoLiveWindow::GoLiveWindow(MainWindow* mainWindow, LiveStreamer& streamer, QWidget* parent)
    : QWidget(parent), _mainWindow(mainWindow), _streamer(streamer) {
    EnableWindowOptionsMenu(this, {true, {}, {}, true});   // right-click: this window's tick boxes and drop-downs
    setWindowTitle("Go Live");
    setWindowFlags(Qt::Window);
    MarkAsPanel(this);
    setStyleSheet(PanelStyleSheet());
    RememberPlacement(this, "goLiveWindow/geometry");   // the same place, on the same screen, next time
    auto* root = new QVBoxLayout(this);

    auto* intro = new QLabel(
        "Streams this whole program (every window of it, nothing else on your screen) and its audio straight to YouTube Live, without OBS. "
        "In YouTube Studio create a live stream, copy its stream key here and press Go Live. Use \"Save a test file\" to try it first.", this);
    intro->setWordWrap(true);
    root->addWidget(intro);

    auto* form = new QFormLayout();
    _form = form;
    _destinationCombo = new QComboBox(this);
    _destinationCombo->addItem("YouTube Live", 0);
    _destinationCombo->addItem("Another RTMP / RTMPS server", 1);
    _destinationCombo->addItem("Save a test file", 2);
    form->addRow("Send to:", _destinationCombo);

    _serverEdit = new QLineEdit(this);
    form->addRow("Server:", _serverEdit);

    _keyEdit = new QLineEdit(this);
    _keyEdit->setEchoMode(QLineEdit::Password);
    _keyEdit->setPlaceholderText("Stream key from YouTube Studio");
    form->addRow("Stream key:", _keyEdit);
    _importObsButton = new QPushButton("Import the key and video settings from OBS", this);
    form->addRow(QString(), _importObsButton);

    auto* fileRow = new QWidget(this);
    _fileRow = fileRow;
    auto* fileLayout = new QHBoxLayout(fileRow);
    fileLayout->setContentsMargins(0, 0, 0, 0);
    _filePathEdit = new QLineEdit(fileRow);
    _browseButton = new QPushButton("Browse...", fileRow);
    fileLayout->addWidget(_filePathEdit, 1);
    fileLayout->addWidget(_browseButton);
    form->addRow("Test file:", fileRow);

    _sizeCombo = new QComboBox(this);
    for (const SizeChoice& s : kSizes) _sizeCombo->addItem(s.label);
    form->addRow("Picture size:", _sizeCombo);
    _fpsCombo = new QComboBox(this);
    for (int fps : {30, 60, 24, 15}) _fpsCombo->addItem(QString("%1 pictures per second").arg(fps), fps);
    form->addRow("Smoothness:", _fpsCombo);
    _captureMethodCombo = new QComboBox(this);
    _captureMethodCombo->addItem("Exact: this program's windows only (uses the main thread)", 0);
    _captureMethodCombo->addItem("Fast: the screen area they cover (recommended)", 1);
    form->addRow("Capture:", _captureMethodCombo);
    _encoderCombo = new QComboBox(this);
    _encoderCombo->addItem("Graphics card if available (recommended)", 0);
    _encoderCombo->addItem("Processor only", 1);
    form->addRow("Encoder:", _encoderCombo);
    _videoKbpsSpin = new QSpinBox(this);
    _videoKbpsSpin->setRange(500, 51000);
    _videoKbpsSpin->setSingleStep(500);
    _videoKbpsSpin->setSuffix(" kbps");
    form->addRow("Video bitrate:", _videoKbpsSpin);
    _audioKbpsCombo = new QComboBox(this);
    for (int kbps : {128, 160, 192, 96}) _audioKbpsCombo->addItem(QString("%1 kbps").arg(kbps), kbps);
    form->addRow("Audio bitrate:", _audioKbpsCombo);
    root->addLayout(form);

    _receiverAudioCheck = new QCheckBox("Include the receiver audio (what you hear)", this);
    _micAudioCheck = new QCheckBox("Include my microphone while I transmit", this);
    _hidePrivateCheck = new QCheckBox("Leave Settings, YouTube Chat and this window out of the picture", this);
    root->addWidget(_receiverAudioCheck);
    root->addWidget(_micAudioCheck);
    root->addWidget(_hidePrivateCheck);

    _openChatCheck = new QCheckBox("Open the YouTube chat when I go live, for this stream address or video ID:", this);
    _chatEdit = new QLineEdit(this);
    _chatEdit->setPlaceholderText("Paste the watch, live or YouTube Studio address of your stream (or leave it: the last one is reused)");
    root->addWidget(_openChatCheck);
    root->addWidget(_chatEdit);

    auto* buttons = new QHBoxLayout();
    _goLiveButton = new QPushButton("Go Live", this);
    _goLiveButton->setMinimumHeight(34);
    _savePictureButton = new QPushButton("Save one picture...", this);
    buttons->addWidget(_goLiveButton, 1);
    buttons->addWidget(_savePictureButton);
    root->addLayout(buttons);
    _statusLabel = new QLabel("Not streaming.", this);
    _statusLabel->setWordWrap(true);
    root->addWidget(_statusLabel);
#ifndef _WIN32
    _goLiveButton->setEnabled(false);
    _savePictureButton->setEnabled(false);
    _statusLabel->setText("Live streaming is not available on Linux yet. You can use OBS Studio instead.");
#endif
    root->addStretch(1);

    // Remembered settings.
    QSettings settings;
    _destinationCombo->setCurrentIndex(std::clamp(settings.value("stream/destination", 0).toInt(), 0, 2));
    _serverEdit->setText(settings.value("stream/server", kYouTubeServer).toString());
    _keyEdit->setText(settings.value("stream/key").toString());
    _filePathEdit->setText(settings.value("stream/filePath",
                                          QDir(QStandardPaths::writableLocation(QStandardPaths::MoviesLocation)).filePath("stream-test.flv")).toString());
    {   // the size is remembered by its width, so adding or moving entries never changes a saved choice
        const int savedWidth = settings.value("stream/sizeWidth", 2560).toInt();
        for (int i = 0; i < static_cast<int>(std::size(kSizes)); ++i) {
            if (kSizes[i].width == savedWidth) _sizeCombo->setCurrentIndex(i);
        }
    }
    _fpsCombo->setCurrentIndex(std::clamp(settings.value("stream/fpsIndex", 1).toInt(), 0, 3));
    _captureMethodCombo->setCurrentIndex(settings.value("stream/captureMethodV2", 1).toInt() == 1 ? 1 : 0);
    _encoderCombo->setCurrentIndex(std::clamp(settings.value("stream/encoder", 0).toInt(), 0, 1));
    _videoKbpsSpin->setValue(settings.value("stream/videoKbps", kSizes[_sizeCombo->currentIndex()].kbps).toInt());
    _audioKbpsCombo->setCurrentIndex(std::clamp(settings.value("stream/audioKbpsIndex", 1).toInt(), 0, 3));
    _receiverAudioCheck->setChecked(settings.value("stream/receiverAudio", true).toBool());
    _micAudioCheck->setChecked(settings.value("stream/micAudio", true).toBool());
    _hidePrivateCheck->setChecked(settings.value("stream/hidePrivate", true).toBool());
    _openChatCheck->setChecked(settings.value("stream/openChat", true).toBool());
    _chatEdit->setText(settings.value("stream/chatUrl").toString());

    ApplyDestinationDefaults();   // for YouTube the address shown is always YouTube's own
    auto saveAll = [this] {
        QSettings s;
        s.setValue("stream/destination", _destinationCombo->currentIndex());
        s.setValue("stream/server", _serverEdit->text().trimmed());
        s.setValue("stream/key", _keyEdit->text().trimmed());
        s.setValue("stream/filePath", _filePathEdit->text());
        s.setValue("stream/sizeWidth", kSizes[std::clamp(_sizeCombo->currentIndex(), 0, static_cast<int>(std::size(kSizes)) - 1)].width);
        s.setValue("stream/fpsIndex", _fpsCombo->currentIndex());
        s.setValue("stream/captureMethodV2", _captureMethodCombo->currentIndex());
        s.setValue("stream/encoder", _encoderCombo->currentIndex());
        s.setValue("stream/videoKbps", _videoKbpsSpin->value());
        s.setValue("stream/audioKbpsIndex", _audioKbpsCombo->currentIndex());
        s.setValue("stream/receiverAudio", _receiverAudioCheck->isChecked());
        s.setValue("stream/micAudio", _micAudioCheck->isChecked());
        s.setValue("stream/hidePrivate", _hidePrivateCheck->isChecked());
        s.setValue("stream/openChat", _openChatCheck->isChecked());
        s.setValue("stream/chatUrl", _chatEdit->text().trimmed());
    };
    connect(_destinationCombo, &QComboBox::currentIndexChanged, this, [this, saveAll](int) {
        ApplyDestinationDefaults();
        UpdateEnabledState();
        saveAll();
    });
    connect(_sizeCombo, &QComboBox::currentIndexChanged, this, [this, saveAll](int index) {
        _videoKbpsSpin->setValue(kSizes[std::clamp(index, 0, static_cast<int>(std::size(kSizes)) - 1)].kbps);   // each size has its own usual bitrate
        saveAll();
    });
    for (auto* edit : {_serverEdit, _keyEdit, _filePathEdit, _chatEdit}) connect(edit, &QLineEdit::editingFinished, this, saveAll);
    connect(_fpsCombo, &QComboBox::currentIndexChanged, this, [saveAll](int) { saveAll(); });
    connect(_captureMethodCombo, &QComboBox::currentIndexChanged, this, [saveAll](int) { saveAll(); });
    connect(_encoderCombo, &QComboBox::currentIndexChanged, this, [saveAll](int) { saveAll(); });
    connect(_audioKbpsCombo, &QComboBox::currentIndexChanged, this, [saveAll](int) { saveAll(); });
    connect(_videoKbpsSpin, &QSpinBox::valueChanged, this, [saveAll](int) { saveAll(); });
    for (auto* check : {_receiverAudioCheck, _micAudioCheck, _hidePrivateCheck, _openChatCheck}) connect(check, &QCheckBox::toggled, this, [saveAll](bool) { saveAll(); });
    connect(_browseButton, &QPushButton::clicked, this, [this, saveAll] {
        const QString path = QFileDialog::getSaveFileName(this, "Test file", _filePathEdit->text(), "FLV video (*.flv)");
        if (!path.isEmpty()) {
            _filePathEdit->setText(path);
            saveAll();
        }
    });
    connect(_goLiveButton, &QPushButton::clicked, this, &GoLiveWindow::OnGoLiveClicked);
    connect(_savePictureButton, &QPushButton::clicked, this, &GoLiveWindow::OnSavePictureClicked);
    connect(_importObsButton, &QPushButton::clicked, this, &GoLiveWindow::OnImportFromObsClicked);

    _captureTimer = new QTimer(this);
    connect(_captureTimer, &QTimer::timeout, this, &GoLiveWindow::OnCaptureTick);
    _excludedTimer = new QTimer(this);
    _excludedTimer->setInterval(50);   // a Settings window that has just opened is covered within a few pictures
    connect(_excludedTimer, &QTimer::timeout, this, [this] {
        if (_fastCapture) _fastCapture->SetExcluded(_hidePrivateCheck->isChecked() ? _mainWindow->StreamPrivateWidgets(this) : std::vector<const QWidget*>{});
    });
    _statusTimer = new QTimer(this);
    _statusTimer->setInterval(500);
    connect(_statusTimer, &QTimer::timeout, this, &GoLiveWindow::UpdateStatus);
    _statusTimer->start();
    UpdateEnabledState();
    resize(560, sizeHint().height());
}

GoLiveWindow::~GoLiveWindow() = default;

// A plain QWidget is not filled by the style sheet, so the panel background is painted here.
void GoLiveWindow::paintEvent(QPaintEvent*) {
    QPainter painter(this);
    painter.fillRect(rect(), PanelGradientBrush(rect(), QColor(0x0b, 0x0c, 0x0f)));
}

void GoLiveWindow::closeEvent(QCloseEvent* event) {
    // Closing the window leaves a running stream running (the stream key stays out of the picture anyway); Stop is the button.
    event->ignore();
    hide();
}

void GoLiveWindow::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    QTimer::singleShot(0, this, [this] { resize(width(), layout()->totalHeightForWidth(width())); });
}

void GoLiveWindow::ApplyDestinationDefaults() {
    if (_destinationCombo->currentIndex() == 0) _serverEdit->setText(kYouTubeServer);
}

void GoLiveWindow::UpdateEnabledState() {
    const bool running = _streamer.IsRunning();
    const int destination = _destinationCombo->currentIndex();
    const bool toFile = destination == 2;
    _destinationCombo->setEnabled(!running);
    _serverEdit->setEnabled(!running && destination == 1);
    _form->setRowVisible(_serverEdit, !toFile);   // the whole row, so its label goes with it
    _keyEdit->setEnabled(!running);
    _form->setRowVisible(_keyEdit, !toFile);
    _form->setRowVisible(_importObsButton, !toFile);
    _importObsButton->setEnabled(!running);
    _filePathEdit->setEnabled(!running);
    _form->setRowVisible(_fileRow, toFile);
    _sizeCombo->setEnabled(!running);
    _fpsCombo->setEnabled(!running);
    _videoKbpsSpin->setEnabled(!running);
    _audioKbpsCombo->setEnabled(!running);
    _encoderCombo->setEnabled(!running);
    _captureMethodCombo->setEnabled(!running);
    _goLiveButton->setText(running ? "Stop" : (toFile ? "Start the test" : "Go Live"));
}

void GoLiveWindow::OnGoLiveClicked() {
    if (_streamer.IsRunning()) {
        _streamer.Stop();
        _captureTimer->stop();
        _excludedTimer->stop();
        _streamer.SetPictureSource({});
        _fastCapture.reset();
        UpdateEnabledState();
        UpdateStatus();
        return;
    }
    const int size = std::clamp(_sizeCombo->currentIndex(), 0, static_cast<int>(std::size(kSizes)) - 1);
    LiveStreamSettings s;
    s.width = kSizes[size].width;
    s.height = kSizes[size].height;
    s.fps = _fpsCombo->currentData().toInt();
    s.videoKbps = _videoKbpsSpin->value();
    s.audioKbps = _audioKbpsCombo->currentData().toInt();
    s.hardwareEncoder = _encoderCombo->currentIndex() == 0;
    if (_destinationCombo->currentIndex() == 2) {
        s.filePath = std::filesystem::path(_filePathEdit->text().toStdWString());
    } else {
        s.url = (_destinationCombo->currentIndex() == 0 ? QString(kYouTubeServer) : _serverEdit->text()).trimmed().toStdString();
        s.streamKey = _keyEdit->text().trimmed().toStdString();
    }
    _streamer.SetSourceEnabled(LiveAudioSource::Rx1, _receiverAudioCheck->isChecked());
    _streamer.SetSourceEnabled(LiveAudioSource::Rx2, _receiverAudioCheck->isChecked());
    _streamer.SetSourceEnabled(LiveAudioSource::Mic, _micAudioCheck->isChecked());
    const bool fastCapture = _captureMethodCombo->currentIndex() == 1;
    if (fastCapture) {
        // Fast: the streaming thread takes the pictures itself (set before the thread starts).
        _fastCapture = std::make_shared<AppWindowCapture>();
        _fastCapture->SetMethod(CaptureMethod::Fast);
        _fastCapture->SetExcluded(_hidePrivateCheck->isChecked() ? _mainWindow->StreamPrivateWidgets(this) : std::vector<const QWidget*>{});
        _streamer.SetPictureSource([capture = _fastCapture] { return capture->Grab(); });
    } else {
        _streamer.SetPictureSource({});
    }
    std::string error;
    if (!_streamer.Start(s, &error)) {
        QMessageBox::warning(this, "Go Live", QString::fromStdString(error));
        _streamer.SetPictureSource({});
        _fastCapture.reset();
        return;
    }
    if (fastCapture) {
        _excludedTimer->start();
    } else {
        _captureTimer->setInterval(std::max(1000 / s.fps, 10));
        _captureTimer->start();
    }
    if (_openChatCheck->isChecked()) _mainWindow->OpenYouTubeChat(_chatEdit->text());   // an empty box opens the chat with the last stream it loaded
    UpdateEnabledState();
    UpdateStatus();
}

void GoLiveWindow::OnImportFromObsClicked() {
    // OBS keeps each profile's streaming service in %APPDATA%/obs-studio/basic/profiles/<profile>/service.json.
    const QString root = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/obs-studio/basic/profiles";
    QString newest;
    QDateTime newestTime;
    QDirIterator it(root, QStringList() << "service.json", QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QFileInfo info(it.next());
        if (newest.isEmpty() || info.lastModified() > newestTime) {
            newest = info.absoluteFilePath();
            newestTime = info.lastModified();
        }
    }
    if (newest.isEmpty()) {
        QMessageBox::information(this, "Import from OBS", "No OBS profile was found on this PC.");
        return;
    }
    QFile file(newest);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::information(this, "Import from OBS", "Could not read the OBS settings file.");
        return;
    }
    const QJsonObject settings = QJsonDocument::fromJson(file.readAll()).object().value("settings").toObject();
    const QString key = settings.value("key").toString().trimmed();
    QString server = settings.value("server").toString().trimmed();
    QStringList imported;
    // The same profile folder holds basic.ini with the output settings (picture size, frame rate, bitrates, encoder).
    {
        QSettings ini(QFileInfo(newest).absolutePath() + "/basic.ini", QSettings::IniFormat);
        const int width = ini.value("Video/OutputCX", 0).toInt();
        for (int i = 0; i < static_cast<int>(std::size(kSizes)); ++i) {
            if (kSizes[i].width == width) {
                _sizeCombo->setCurrentIndex(i);
                imported << QString("size %1 x %2").arg(kSizes[i].width).arg(kSizes[i].height);
            }
        }
        const int fps = ini.value("Video/FPSType", 0).toInt() == 0 ? ini.value("Video/FPSCommon", 0).toString().section(' ', 0, 0).toInt() : ini.value("Video/FPSInt", 0).toInt();
        if (const int index = _fpsCombo->findData(fps); index >= 0) {
            _fpsCombo->setCurrentIndex(index);
            imported << QString("%1 pictures per second").arg(fps);
        }
        const int videoKbps = ini.value("SimpleOutput/VBitrate", 0).toInt();
        if (videoKbps >= 500) {
            _videoKbpsSpin->setValue(videoKbps);   // after the size, which would otherwise reset it to its usual bitrate
            imported << QString("%1 kbps video").arg(videoKbps);
        }
        const int audioKbps = ini.value("SimpleOutput/ABitrate", 0).toInt();
        int bestAudio = -1;
        for (int i = 0; i < _audioKbpsCombo->count(); ++i) {
            if (audioKbps > 0 && (bestAudio < 0 || std::abs(_audioKbpsCombo->itemData(i).toInt() - audioKbps) < std::abs(_audioKbpsCombo->itemData(bestAudio).toInt() - audioKbps))) bestAudio = i;
        }
        if (bestAudio >= 0) {
            _audioKbpsCombo->setCurrentIndex(bestAudio);
            imported << QString("%1 kbps audio").arg(_audioKbpsCombo->itemData(bestAudio).toInt());
        }
        const QString encoder = ini.value("SimpleOutput/StreamEncoder", "x264").toString();
        if (encoder.compare("x264", Qt::CaseInsensitive) != 0) {
            _encoderCombo->setCurrentIndex(0);   // OBS uses a hardware encoder
            imported << "graphics card encoder";
        }
    }
    if (key.isEmpty()) {
        QMessageBox::information(this, "Import from OBS",
                                 "The most recent OBS profile has no stream key saved (OBS may be connected to your YouTube account instead), so only its video settings were imported: " + imported.join(", ") + ". Copy the key from YouTube Studio.");
        return;
    }
    imported.prepend("stream key");
    _keyEdit->setText(key);
    if (server.startsWith("rtmp", Qt::CaseInsensitive)) {
        _serverEdit->setText(server);
        _destinationCombo->setCurrentIndex(server.contains("youtube", Qt::CaseInsensitive) ? 0 : 1);
    }
    QSettings s;
    s.setValue("stream/key", key);
    s.setValue("stream/server", _serverEdit->text().trimmed());
    s.setValue("stream/destination", _destinationCombo->currentIndex());
    QMessageBox::information(this, "Import from OBS", "Imported from your OBS settings: " + imported.join(", ") + ".");
}

void GoLiveWindow::OnCaptureTick() {
    if (!_streamer.IsRunning()) {
        _captureTimer->stop();
        UpdateEnabledState();
        return;
    }
    if (!_streamer.WantsPicture()) return;   // the encoder is still busy: skip this picture rather than queue up
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now < _skipUntilMs) return;           // the last picture was expensive: give the main thread some time back
    QElapsedTimer timer;
    timer.start();
    _capture.SetMethod(_captureMethodCombo->currentIndex() == 1 ? CaptureMethod::Fast : CaptureMethod::Exact);
    _capture.SetExcluded(_hidePrivateCheck->isChecked() ? _mainWindow->StreamPrivateWidgets(this) : std::vector<const QWidget*>{});
    _streamer.PushPicture(_capture.Grab());
    const double ms = static_cast<double>(timer.nsecsElapsed()) / 1e6;
    _captureMs = _captureMs == 0.0 ? ms : 0.8 * _captureMs + 0.2 * ms;
    _skipUntilMs = now + static_cast<qint64>(ms * 2.0);   // never more than about a third of the main thread
}

void GoLiveWindow::OnSavePictureClicked() {
    _capture.SetMethod(_captureMethodCombo->currentIndex() == 1 ? CaptureMethod::Fast : CaptureMethod::Exact);
    _capture.SetExcluded(_hidePrivateCheck->isChecked() ? _mainWindow->StreamPrivateWidgets(this) : std::vector<const QWidget*>{});
    const QImage picture = _capture.Grab();
    if (picture.isNull()) {
        QMessageBox::information(this, "Go Live", "There is no program window to capture.");
        return;
    }
    const QString path = QFileDialog::getSaveFileName(
        this, "Save one picture", QDir(QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)).filePath("stream-picture.png"), "PNG image (*.png)");
    if (!path.isEmpty()) picture.save(path);
}

void GoLiveWindow::UpdateStatus() {
    const LiveStatus s = _streamer.Status();
    QString text;
    QString colour;
    switch (s.state) {
#ifdef _WIN32
    case LiveState::Idle: text = "Not streaming."; break;
#else
    case LiveState::Idle: text = "Live streaming is not available on Linux yet. You can use OBS Studio instead."; break;
#endif
    case LiveState::Connecting: text = "Connecting..."; break;
    case LiveState::Live: {
        const int total = static_cast<int>(s.seconds);
        text = QString("%1  %2:%3:%4   %5 kbps   %6 pictures   %7 dropped")
                   .arg(_destinationCombo->currentIndex() == 2 ? "TESTING" : "LIVE")
                   .arg(total / 3600)
                   .arg(total / 60 % 60, 2, 10, QChar('0'))
                   .arg(total % 60, 2, 10, QChar('0'))
                   .arg(static_cast<int>(s.kbps))
                   .arg(s.videoFrames)
                   .arg(s.droppedFrames) + QString("\ncapture %1 ms, encode %2 ms per picture (budget %3 ms)\nEncoder: %4\nDropped: %5 before the encoder, %6 by the encoder").arg(_captureMethodCombo->currentIndex() == 1 ? s.captureMs : _captureMs, 0, 'f', 1).arg(s.workerMs, 0, 'f', 1).arg(1000 / std::max(1, _fpsCombo->currentData().toInt())).arg(QString::fromStdString(s.encoderName)).arg(s.queueDropped).arg(s.encoderDropped);
        colour = "#e04040";
        break;
    }
    case LiveState::Failed: text = "Stopped: " + QString::fromStdString(s.message); colour = "#e0a030"; break;
    case LiveState::Stopped: text = "Stopped."; break;
    }
    if (s.state == LiveState::Live && _captureMethodCombo->currentIndex() == 0 && _captureMs > 40.0) {
        text += "\nCapture is slow and uses the main thread: stop, choose Capture: Fast, and go live again.";
    }
    _statusLabel->setText(text);
    _statusLabel->setStyleSheet(colour.isEmpty() ? QString() : QString("color: %1;").arg(colour));
    if (!_streamer.IsRunning() && _goLiveButton->text() == "Stop") {   // the stream ended by itself (the server dropped it)
        _captureTimer->stop();
        _excludedTimer->stop();
        _streamer.SetPictureSource({});
        _fastCapture.reset();
        UpdateEnabledState();
    }
    // A longer message, or an extra row, still gets its room.
    if (const int needed = layout()->totalHeightForWidth(width()); isVisible() && needed > height()) resize(width(), needed);
}

} // namespace hl2::gui
