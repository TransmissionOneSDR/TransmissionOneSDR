#include "camera_window.hpp"
#include "window_options_menu.hpp"

#include <QCheckBox>
#include <QDateTime>
#include <QCloseEvent>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>

#include "theme.hpp"
#include "window_placement.hpp"

namespace hl2::gui {

CameraView::CameraView(QWidget* parent) : QWidget(parent) {
    setMinimumSize(320, 200);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void CameraView::SetFrame(const QImage& frame) {
    _frame = frame;
    update();
}

void CameraView::SetMirrored(bool mirrored) {
    _mirrored = mirrored;
    update();
}

void CameraView::SetMessage(const QString& message) {
    _message = message;
    update();
}

void CameraView::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);

    // The same card as the VFO display: dark rounded rectangle, taking the panel gradient when that option is on.
    p.setPen(QPen(QColor("#26282d"), 1));
    p.setBrush(PanelGradientBrush(rect(), QColor("#101114")));
    p.drawRoundedRect(rect().adjusted(0, 0, -1, -1), 8, 8);

    if (_frame.isNull()) {
        p.setPen(QColor("#9a9a9e"));
        p.drawText(rect().adjusted(16, 16, -16, -16), Qt::AlignCenter | Qt::TextWordWrap, _message);
        return;
    }
    // Fit the picture inside the card, keeping its shape.
    const QRect area = rect().adjusted(6, 6, -6, -6);
    const QSize size = _frame.size().scaled(area.size(), Qt::KeepAspectRatio);
    const QRect target(area.left() + (area.width() - size.width()) / 2, area.top() + (area.height() - size.height()) / 2, size.width(), size.height());
    p.setClipRegion(QRegion(target));
    p.drawImage(target, _mirrored ? _frame.flipped(Qt::Horizontal) : _frame);
}

CameraWindow::CameraWindow(QWidget* parent) : QWidget(parent) {
    EnableWindowOptionsMenu(this, {true, {}, {}, true});   // right-click: this window's tick boxes and drop-downs
    OfferHudInOptionsMenu(this, "camera");
    setWindowTitle("Transmission One SDR Camera");
    MarkAsPanel(this);   // floating panels follow RX1's accent colour (see theme.hpp)
    setStyleSheet(PanelStyleSheet());
    resize(680, 500);

    QSettings settings;
    if (settings.contains("cameraWindow/geometry")) restoreGeometry(settings.value("cameraWindow/geometry").toByteArray());
    KeepOnAScreen(this);   // "this monitor only"

    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(8, 8, 8, 8);
    rootLayout->setSpacing(6);

    auto* controls = new QWidget(this);
    auto* controlsLayout = new QHBoxLayout(controls);
    controlsLayout->setContentsMargins(0, 0, 0, 0);
    _deviceCombo = new QComboBox(controls);
    _deviceCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    controlsLayout->addWidget(_deviceCombo, 1);
    _refreshButton = new QPushButton("Refresh", controls);
    controlsLayout->addWidget(_refreshButton);
    _startButton = new QPushButton("Start", controls);
    controlsLayout->addWidget(_startButton);
    _mirrorCheck = new QCheckBox("Mirror", controls);
    controlsLayout->addWidget(_mirrorCheck);
    _startButton->setText("Start camera");
    _refreshButton->setText("Look for cameras again");
    _deviceCombo->setProperty("optionsMenuText", "Camera");
    for (QWidget* control : {static_cast<QWidget*>(_deviceCombo), static_cast<QWidget*>(_refreshButton), static_cast<QWidget*>(_startButton),
                             static_cast<QWidget*>(_mirrorCheck)})
        MoveToOptionsMenu(control);
    controls->setFixedHeight(0);   // only holds the controls that are now in the right-click menu
    rootLayout->addWidget(controls);

    _view = new CameraView(this);
    rootLayout->addWidget(_view, 1);

    _statusLabel = new QLabel(this);
    _statusLabel->setObjectName("captionLabel");
    _statusLabel->setWordWrap(true);
    rootLayout->addWidget(_statusLabel);

    _pollTimer = new QTimer(this);
    _pollTimer->setInterval(33);
    connect(_pollTimer, &QTimer::timeout, this, &CameraWindow::PollFrame);

    _mirrorCheck->setChecked(settings.value("cameraWindow/mirror", false).toBool());
    _view->SetMirrored(_mirrorCheck->isChecked());
    connect(_mirrorCheck, &QCheckBox::toggled, this, [this](bool on) {
        _view->SetMirrored(on);
        QSettings().setValue("cameraWindow/mirror", on);
    });
    connect(_refreshButton, &QPushButton::clicked, this, &CameraWindow::RefreshDevices);
    connect(_startButton, &QPushButton::clicked, this, [this] {
        if (_capture) StopCamera(); else StartCamera();
    });
    connect(_deviceCombo, &QComboBox::activated, this, [this](int) {
        if (_deviceCombo->currentIndex() >= 0 && static_cast<size_t>(_deviceCombo->currentIndex()) < _devices.size()) {
            QSettings().setValue("cameraWindow/device", _devices[static_cast<size_t>(_deviceCombo->currentIndex())].symbolicLink);
        }
        if (_capture) { StopCamera(); StartCamera(); }   // switch cameras while running
    });

    RefreshDevices();
}

CameraWindow::~CameraWindow() { _capture.reset(); }

void CameraWindow::RefreshDevices() {
    const bool wasRunning = _capture != nullptr;
    StopCamera();
    _devices = CameraCapture::ListDevices();
    const QString last = QSettings().value("cameraWindow/device").toString();
    _deviceCombo->clear();
    int select = 0;
    for (size_t i = 0; i < _devices.size(); ++i) {
        _deviceCombo->addItem(_devices[i].name);
        if (_devices[i].symbolicLink == last) select = static_cast<int>(i);
    }
    const bool any = !_devices.empty();
    if (any) _deviceCombo->setCurrentIndex(select);
    _deviceCombo->setEnabled(any);
    _startButton->setEnabled(any);
    _view->SetFrame({});
    _view->SetMessage(any ? "Right-click and choose Start camera." : "No camera found.\nPlug one in, then right-click and choose Look for cameras again.");
    _statusLabel->setText(any ? QString("%1 camera%2 found.").arg(_devices.size()).arg(_devices.size() == 1 ? "" : "s") : "No camera found.");
#ifndef _WIN32
    _view->SetMessage("The camera is not available on Linux yet.");
    _statusLabel->setText("Not available on Linux yet.");
#endif
    if (wasRunning && any) StartCamera();
}

void CameraWindow::StartCamera() {
    const int index = _deviceCombo->currentIndex();
    if (index < 0 || static_cast<size_t>(index) >= _devices.size()) return;
    _capture = std::make_unique<CameraCapture>(_devices[static_cast<size_t>(index)].symbolicLink);
    _shownSequence = -1;
    _startButton->setText("Stop camera");
    _view->SetMessage("Starting the camera...");
    _statusLabel->setText(QString("Starting %1...").arg(_devices[static_cast<size_t>(index)].name));
    _pollTimer->start();
}

void CameraWindow::StopCamera() {
    _pollTimer->stop();
    _capture.reset();   // joins the worker and releases the camera
    _startButton->setText("Start camera");
    if (!_devices.empty()) {
        _view->SetFrame({});
        _view->SetMessage("Right-click and choose Start camera.");
    }
}

QImage CameraWindow::CurrentFrame() const { return _capture && !_capture->Failed() ? _capture->Frame() : QImage(); }
bool CameraWindow::Mirrored() const { return _mirrorCheck->isChecked(); }
QString CameraWindow::StatusText() const { return _statusLabel->text(); }
void CameraWindow::ToggleMirror() { _mirrorCheck->click(); }

void CameraWindow::ToggleStartStop() {
    if (_capture) {
        StopCamera();
        _statusLabel->setText("The camera is off.");
    } else {
        if (_devices.empty()) RefreshDevices();
        StartCamera();
    }
}

void CameraWindow::HudHeartbeat() { _hudSeenMs = QDateTime::currentMSecsSinceEpoch(); }
bool CameraWindow::HudWatching() const { return _hudSeenMs > 0 && QDateTime::currentMSecsSinceEpoch() - _hudSeenMs < 3000; }

void CameraWindow::PollFrame() {
    if (!_capture) return;
    if (!isVisible() && !HudWatching()) {   // the HUD that was keeping it on has gone
        StopCamera();
        return;
    }
    if (_capture->Failed()) {
        const QString name = _deviceCombo->currentText();
        StopCamera();
        _view->SetMessage("The camera could not be opened.\nIt may be in use by another program, unplugged, or blocked in "
                          "Windows Settings > Privacy > Camera.");
        _statusLabel->setText(QString("Could not open %1.").arg(name));
        return;
    }
    const qint64 sequence = _capture->Sequence();
    if (sequence == _shownSequence) return;
    _shownSequence = sequence;
    _view->SetFrame(_capture->Frame());
    _statusLabel->setText(QString("%1 - live").arg(_deviceCombo->currentText()));
}

void CameraWindow::closeEvent(QCloseEvent* event) {
    QSettings().setValue("cameraWindow/geometry", saveGeometry());
    event->ignore();
    hide();
}

void CameraWindow::hideEvent(QHideEvent* event) {
    QWidget::hideEvent(event);
    if (_capture && !HudWatching()) StopCamera();   // a hidden panel does not keep the camera on (unless its HUD is showing it)
}

void CameraWindow::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    if (_devices.empty()) RefreshDevices();   // a camera may have been plugged in since the panel was last open
}

} // namespace hl2::gui
