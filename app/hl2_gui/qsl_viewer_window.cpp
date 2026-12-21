#include "qsl_viewer_window.hpp"
#include "window_options_menu.hpp"

#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QShowEvent>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <QDirIterator>

#include "qsl_cards.hpp"
#include "theme.hpp"
#include "window_placement.hpp"

namespace hl2::gui {

namespace {
constexpr double kMaxZoom = 16.0;
}

// ---- the picture area -------------------------------------------------------------------------------------------------------------------------

QslImageView::QslImageView(QWidget* parent) : QWidget(parent) {
    setMinimumSize(320, 220);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
}

void QslImageView::SetImage(const QImage& image, const QString& message, bool keepZoom) {
    _image = image;
    _message = message;
    if (!keepZoom || image.isNull()) {
        _zoom = 1.0;
        _pan = QPointF();
    }
    _dragging = false;
    ClampPan();
    setCursor(IsZoomed() ? Qt::OpenHandCursor : Qt::ArrowCursor);
    update();
    emit ZoomChanged(_zoom);
}

void QslImageView::SetCaption(const QString& caption) {
    if (caption == _caption) return;
    _caption = caption;
    ClampPan();
    update();
}

QRectF QslImageView::CardArea() const {
    const double line = _caption.isEmpty() || _image.isNull() ? 0.0 : fontMetrics().height() + 4.0;
    return QRectF(0.0, 0.0, width(), std::max(1.0, height() - line));
}

// Right under the card; never off the bottom, however far a zoomed card reaches.
QRectF QslImageView::CaptionRect() const {
    if (_caption.isEmpty() || _image.isNull()) return {};
    const double line = fontMetrics().height() + 4.0;
    return QRectF(0.0, std::min(ImageRect().bottom(), CardArea().bottom()), width(), line);
}

// Where the card is drawn: the whole card fitted to the window, made `_zoom` times larger and moved by `_pan`.
QRectF QslImageView::ImageRect() const {
    const QRectF area = CardArea();
    const QSizeF fit = QSizeF(_image.size()).scaled(area.size(), Qt::KeepAspectRatio);   // a small card is also enlarged to fill the window
    const QSizeF shown = fit * _zoom;
    const QPointF centre = area.center() + _pan;
    return QRectF(centre.x() - shown.width() / 2.0, centre.y() - shown.height() / 2.0, shown.width(), shown.height());
}

// The card may not be dragged off the window: along an axis where it is smaller than the window it stays centred.
void QslImageView::ClampPan() {
    if (_image.isNull()) {
        _pan = QPointF();
        return;
    }
    const QRectF area = CardArea();
    const QSizeF shown = QSizeF(_image.size()).scaled(area.size(), Qt::KeepAspectRatio) * _zoom;
    const double maxX = std::max(0.0, (shown.width() - area.width()) / 2.0);
    const double maxY = std::max(0.0, (shown.height() - area.height()) / 2.0);
    _pan.setX(std::clamp(_pan.x(), -maxX, maxX));
    _pan.setY(std::clamp(_pan.y(), -maxY, maxY));
}

void QslImageView::ZoomBy(double factor, const QPointF& anchor) {
    if (_image.isNull()) return;
    const double zoom = std::clamp(_zoom * factor, 1.0, kMaxZoom);
    if (std::abs(zoom - _zoom) < 1e-9) return;
    const QPointF middle = CardArea().center();
    const QPointF cardCentre = middle + _pan;
    const QPointF moved = anchor - (anchor - cardCentre) * (zoom / _zoom);   // the point under the anchor stays under it
    _zoom = zoom;
    _pan = moved - middle;
    ClampPan();
    setCursor(IsZoomed() ? Qt::OpenHandCursor : Qt::ArrowCursor);
    update();
    emit ZoomChanged(_zoom);
}

void QslImageView::ResetZoom() {
    if (!IsZoomed() && _pan.isNull()) return;
    _zoom = 1.0;
    _pan = QPointF();
    setCursor(Qt::ArrowCursor);
    update();
    emit ZoomChanged(_zoom);
}

void QslImageView::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    ClampPan();
}

void QslImageView::paintEvent(QPaintEvent*) {
    QPainter p(this);
    p.fillRect(rect(), Qt::black);
    if (_image.isNull()) {
        p.setPen(QColor(200, 205, 215));
        p.drawText(rect().adjusted(20, 20, -20, -20), Qt::AlignCenter | Qt::TextWordWrap, _message);
        return;
    }
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.save();
    p.setClipRect(CardArea());   // a zoomed card stays out of the caption's line
    p.drawImage(ImageRect(), _image);
    p.restore();
    if (!_caption.isEmpty()) {
        p.setPen(QColor(230, 234, 242));
        p.drawText(CaptionRect(), Qt::AlignCenter, fontMetrics().elidedText(_caption, Qt::ElideMiddle, width() - 12));
    }
}

void QslImageView::wheelEvent(QWheelEvent* event) {
    if (event->modifiers() & Qt::ControlModifier) {
        ZoomBy(std::pow(1.0015, event->angleDelta().y()), event->position());   // a normal wheel notch (120) is about a fifth larger
    } else if (event->angleDelta().y() > 0) {
        emit Previous();
    } else if (event->angleDelta().y() < 0) {
        emit Next();
    }
    event->accept();
}

void QslImageView::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && IsZoomed()) {
        _dragging = true;
        _dragLast = event->position().toPoint();
        setCursor(Qt::ClosedHandCursor);
    }
    QWidget::mousePressEvent(event);
}

void QslImageView::mouseMoveEvent(QMouseEvent* event) {
    if (_dragging) {
        const QPoint here = event->position().toPoint();
        _pan += QPointF(here - _dragLast);
        _dragLast = here;
        ClampPan();
        update();
    }
    QWidget::mouseMoveEvent(event);
}

void QslImageView::mouseReleaseEvent(QMouseEvent* event) {
    if (_dragging) {
        _dragging = false;
        setCursor(IsZoomed() ? Qt::OpenHandCursor : Qt::ArrowCursor);
    }
    QWidget::mouseReleaseEvent(event);
}

void QslImageView::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) emit DoubleClicked();
}

// ---- the window ---------------------------------------------------------------------------------------------------------------------------------

QslViewerWindow::QslViewerWindow(QWidget* parent) : QWidget(parent) {
    EnableWindowOptionsMenu(this, {true, {}, {}, true});   // right-click: this window's tick boxes and drop-downs
    OfferHudInOptionsMenu(this, "qsl");
    setWindowTitle("Transmission One SDR - QSL Cards");
    MarkAsPanel(this);
    setStyleSheet(PanelStyleSheet());
    resize(900, 680);
    setFocusPolicy(Qt::StrongFocus);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(8, 8, 8, 8);
    root->setSpacing(6);

    _controls = new QWidget(this);
    auto* controlsLayout = new QVBoxLayout(_controls);
    controlsLayout->setContentsMargins(0, 0, 0, 0);
    controlsLayout->setSpacing(4);
    auto* top = new QHBoxLayout();
    _folderButton = new QPushButton("Choose folder...", _controls);
    connect(_folderButton, &QPushButton::clicked, this, [this] { ChooseFolder(); });
    MoveToOptionsMenu(_folderButton);
    _folderLabel = new QLabel(_controls);
    _folderLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    top->addWidget(_folderLabel, 1);
    _subfolders = new QCheckBox("Include subfolders", _controls);
    MoveToOptionsMenu(_subfolders);
    top->addWidget(new QLabel("Right-click for options", _controls));
    controlsLayout->addLayout(top);

    auto* bottom = new QHBoxLayout();
    _previous = new QPushButton("<  Previous", _controls);
    _play = new QPushButton("Play", _controls);
    _next = new QPushButton("Next  >", _controls);
    bottom->addWidget(_previous);
    bottom->addWidget(_play);
    bottom->addWidget(_next);
    bottom->addSpacing(12);
    bottom->addWidget(new QLabel("Every", _controls));
    _seconds = new QSpinBox(_controls);
    _seconds->setRange(2, 120);
    _seconds->setSuffix(" s");
    bottom->addWidget(_seconds);
    _order = new QComboBox(_controls);
    _order->addItem("By name", 0);
    _order->addItem("Newest first", 1);
    _order->addItem("Random", 2);
    _order->setProperty("optionsMenuText", "Order");
    MoveToOptionsMenu(_order);
    bottom->addStretch(1);
    _fullScreenButton = new QPushButton("Full screen", _controls);
    MoveToOptionsMenu(_fullScreenButton);
    controlsLayout->addLayout(bottom);

    auto* findRow = new QHBoxLayout();
    findRow->addWidget(new QLabel("Find call:", _controls));
    _find = new QLineEdit(_controls);
    _find->setClearButtonEnabled(true);
    _find->setPlaceholderText("a callsign, or part of a file name");
    _find->setMaximumWidth(260);
    findRow->addWidget(_find);
    findRow->addStretch(1);
    findRow->addWidget(new QLabel("Zoom", _controls));
    _zoomOut = new QPushButton("-", _controls);
    _zoomOut->setFixedWidth(34);
    _zoomLabel = new QLabel("Fit", _controls);
    _zoomLabel->setMinimumWidth(44);
    _zoomLabel->setAlignment(Qt::AlignCenter);
    _zoomIn = new QPushButton("+", _controls);
    _zoomIn->setFixedWidth(34);
    _zoomFit = new QPushButton("Fit", _controls);
    _zoomFit->setFixedWidth(44);
    findRow->addWidget(_zoomOut);
    findRow->addWidget(_zoomLabel);
    findRow->addWidget(_zoomIn);
    findRow->addWidget(_zoomFit);
    controlsLayout->addLayout(findRow);
    root->addWidget(_controls);

    _view = new QslImageView(this);
    root->addWidget(_view, 1);

    QSettings settings;
    _folder = settings.value("qslViewer/folder").toString();
    _seconds->setValue(settings.value("qslViewer/seconds", 6).toInt());
    _subfolders->setChecked(settings.value("qslViewer/subfolders", true).toBool());
    _order->setCurrentIndex(std::max(0, _order->findData(settings.value("qslViewer/order", 0).toInt())));
    if (settings.contains("qslViewer/geometry")) restoreGeometry(settings.value("qslViewer/geometry").toByteArray());
    KeepOnAScreen(this);

    _timer = new QTimer(this);
    connect(_timer, &QTimer::timeout, this, [this] {
        if (_view->IsZoomed()) return;   // someone is looking closely at this card
        Step(1);
    });
    _rescanTimer = new QTimer(this);
    _rescanTimer->setSingleShot(true);
    _rescanTimer->setInterval(800);   // a folder being copied into fires many changes; the list is read once they stop
    connect(_rescanTimer, &QTimer::timeout, this, [this] { Rescan(); });
    _watcher = new QFileSystemWatcher(this);
    connect(_watcher, &QFileSystemWatcher::directoryChanged, this, [this] { _rescanTimer->start(); });

    connect(_previous, &QPushButton::clicked, this, [this] { Step(-1); });
    connect(_next, &QPushButton::clicked, this, [this] { Step(1); });
    connect(_play, &QPushButton::clicked, this, [this] { SetPlaying(!_playing); });
    connect(_fullScreenButton, &QPushButton::clicked, this, [this] { ToggleFullScreen(); });
    connect(_view, &QslImageView::Next, this, [this] { Step(1); });
    connect(_view, &QslImageView::Previous, this, [this] { Step(-1); });
    connect(_view, &QslImageView::DoubleClicked, this, [this] { ToggleFullScreen(); });
    connect(_view, &QslImageView::ZoomChanged, this, [this](double) { UpdateZoomLabel(); });
    connect(_zoomIn, &QPushButton::clicked, this, [this] { _view->ZoomBy(1.5); });
    connect(_zoomOut, &QPushButton::clicked, this, [this] { _view->ZoomBy(1.0 / 1.5); });
    connect(_zoomFit, &QPushButton::clicked, this, [this] { _view->ResetZoom(); });
    connect(_find, &QLineEdit::textEdited, this, [this](const QString&) {   // typed by the operator (not set by the logbook): any part of a name matches
        _findWholeWord = false;
        _dateHint.clear();
        ApplyFilter(false);
    });
    connect(_seconds, &QSpinBox::valueChanged, this, [this](int v) {
        QSettings().setValue("qslViewer/seconds", v);
        if (_playing) _timer->start(v * 1000);
    });
    connect(_order, &QComboBox::currentIndexChanged, this, [this](int) {
        QSettings().setValue("qslViewer/order", _order->currentData().toInt());
        Rescan();
    });
    connect(_subfolders, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue("qslViewer/subfolders", on);
        Rescan();
    });
    UpdateZoomLabel();
    Rescan();
}

void QslViewerWindow::UpdateZoomLabel() {
    const double zoom = _view->Zoom();
    _zoomLabel->setText(_view->IsZoomed() ? QString("%1%").arg(std::lround(zoom * 100.0)) : QString("Fit"));
    _zoomOut->setEnabled(_view->IsZoomed());
    _zoomFit->setEnabled(_view->IsZoomed());
    _zoomIn->setEnabled(zoom < 15.99);
}

void QslViewerWindow::ChooseFolder() {
    const QString start = _folder.isEmpty() ? QDir::homePath() : _folder;
    const QString chosen = QFileDialog::getExistingDirectory(this, "Folder with your QSL card pictures", start);
    if (chosen.isEmpty()) return;
    _folder = chosen;
    QSettings().setValue("qslViewer/folder", _folder);
    _index = 0;
    Rescan();
}

// Reads the folder again, keeping the card on screen if it is still there.
void QslViewerWindow::Rescan() {
    if (!_watcher->directories().isEmpty()) _watcher->removePaths(_watcher->directories());
    _folderLabel->setText(_folder.isEmpty() ? QString("No folder chosen yet") : _folder);
    _allFiles = qsl::ListCards(_folder, _subfolders->isChecked(), _order->currentData().toInt());
    if (!_folder.isEmpty() && QDir(_folder).exists()) {
        QStringList watched{_folder};
        if (_subfolders->isChecked()) {
            QDirIterator dirs(_folder, QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
            while (dirs.hasNext()) watched << dirs.next();
        }
        _watcher->addPaths(watched);
    }
    _preloadedPath.clear();
    ApplyFilter(true);
}

// _files = the cards to show: all of them, or the ones the Find box (or the logbook) asks for.
void QslViewerWindow::ApplyFilter(bool keepCurrent) {
    const QString current = (keepCurrent && _index >= 0 && _index < _files.size()) ? _files[_index] : QString();
    const QString text = _find->text().trimmed();
    if (text.isEmpty()) {
        _files = _allFiles;
    } else {
        _files.clear();
        for (const QString& path : _allFiles) {
            if (qsl::CardMatches(_folder, path, text, _findWholeWord)) _files << path;
        }
        if (_files.isEmpty() && _findWholeWord) {   // a card named G4ABC2024.jpg: no whole word, but it still carries the call
            for (const QString& path : _allFiles) {
                if (qsl::CardMatches(_folder, path, text, false)) _files << path;
            }
        }
        if (_files.isEmpty() && _findWholeWord && text.contains('/')) {   // logged as DL1ABC/P but the card is filed as DL1ABC
            const QString base = qsl::BaseCall(text);
            for (const QString& path : _allFiles) {
                if (qsl::CardMatches(_folder, path, base, true)) _files << path;
            }
        }
        if (!_dateHint.isEmpty()) {
            std::stable_partition(_files.begin(), _files.end(), [&](const QString& path) { return qsl::CardMentionsDate(_folder, path, _dateHint); });
        }
    }
    const int where = current.isEmpty() ? -1 : static_cast<int>(_files.indexOf(current));
    _index = where >= 0 ? where : 0;
    ShowCurrent();
}

void QslViewerWindow::ShowForCall(const QString& call, const QString& qsoDate) {
    _findWholeWord = true;
    _dateHint = qsoDate;
    {
        const QSignalBlocker blocker(_find);
        _find->setText(call.trimmed().toUpper());
    }
    SetPlaying(false);   // a card asked for stays up
    _view->ResetZoom();
    ApplyFilter(false);
}

bool QslViewerWindow::ShowForCallIfCard(const QString& call) {
    ShowForCall(call, QString());
    return !_files.isEmpty();
}

void QslViewerWindow::Step(int delta) {
    if (_files.isEmpty()) return;
    const int n = static_cast<int>(_files.size());
    _index = ((_index + delta) % n + n) % n;
    ShowCurrent();
    if (_playing) _timer->start(_seconds->value() * 1000);   // a manual step restarts the wait
}

void QslViewerWindow::ShowCurrent() {
    const bool any = !_files.isEmpty();
    _previous->setEnabled(any);
    _next->setEnabled(any);
    _play->setEnabled(any);
    if (!any) {
        const QString text = _find->text().trimmed();
        QString message;
        if (_folder.isEmpty()) message = "Right-click and choose Choose folder to pick the folder that holds your QSL card pictures.";
        else if (_allFiles.isEmpty()) message = "No pictures found in this folder.";
        else message = QString("No card found for \"%1\".\n\nA card is found by the callsign in its file name or in the name of the folder it is in, "
                               "for example %1.jpg, %1_2024-03-15.png or a folder called %1. For a call with a slash use a dash or underscore (G4ABC-P.jpg).").arg(text);
        _view->SetImage(QImage(), message);
        _captionText.clear();
        _view->SetCaption(QString());
        _shownPath.clear();
        return;
    }
    const QString path = _files[_index];
    QImage image;
    if (_preloadedPath == path && !_preloaded.isNull()) image = _preloaded;
    else image = qsl::LoadCard(path);
    const bool same = path == _shownPath;   // the folder was only re-read: the card stays as the operator left it
    if (image.isNull()) _view->SetImage(QImage(), "This picture could not be read:\n" + QFileInfo(path).fileName());
    else _view->SetImage(image, QString(), same);
    _shownPath = path;
    const QString text = _find->text().trimmed();
    _captionText = QString("%1     (%2 of %3%4)").arg(QFileInfo(path).completeBaseName()).arg(_index + 1).arg(_files.size()).arg(text.isEmpty() ? QString() : QString(", matching %1").arg(text));
    _view->SetCaption(isFullScreen() ? QString() : _captionText);
    // The next card is read ahead so the show never waits on a large scan.
    const int next = (_index + 1) % static_cast<int>(_files.size());
    if (next != _index) {
        _preloaded = qsl::LoadCard(_files[next]);
        _preloadedPath = _files[next];
    }
}

void QslViewerWindow::SetPlaying(bool playing) {
    _playing = playing && !_files.isEmpty();
    _play->setText(_playing ? "Pause" : "Play");
    if (_playing) _timer->start(_seconds->value() * 1000);
    else _timer->stop();
}

void QslViewerWindow::ToggleFullScreen() {
    if (isFullScreen()) {
        showNormal();
        _controls->show();
        _view->SetCaption(_captionText);
    } else {
        _controls->hide();   // only the card, on black
        _view->SetCaption(QString());
        showFullScreen();
    }
    setFocus();
}

void QslViewerWindow::keyPressEvent(QKeyEvent* event) {
    switch (event->key()) {
    case Qt::Key_Right:
    case Qt::Key_Down:
    case Qt::Key_PageDown: Step(1); break;
    case Qt::Key_Left:
    case Qt::Key_Up:
    case Qt::Key_PageUp: Step(-1); break;
    case Qt::Key_Space: SetPlaying(!_playing); break;
    case Qt::Key_Plus:
    case Qt::Key_Equal: _view->ZoomBy(1.5); break;
    case Qt::Key_Minus: _view->ZoomBy(1.0 / 1.5); break;
    case Qt::Key_0: _view->ResetZoom(); break;
    case Qt::Key_F:
    case Qt::Key_F11: ToggleFullScreen(); break;
    case Qt::Key_Escape:
        if (isFullScreen()) ToggleFullScreen();
        break;
    default: QWidget::keyPressEvent(event);
    }
}

void QslViewerWindow::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    Rescan();   // pictures may have been added while the window was away
    setFocus();
}

void QslViewerWindow::closeEvent(QCloseEvent* event) {
    SetPlaying(false);
    if (isFullScreen()) showNormal();
    QSettings().setValue("qslViewer/geometry", saveGeometry());
    event->ignore();
    hide();
}

} // namespace hl2::gui
