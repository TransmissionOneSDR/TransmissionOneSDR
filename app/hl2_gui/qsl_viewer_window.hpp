#pragma once

#include <QImage>
#include <QPointF>
#include <QRectF>
#include <QStringList>
#include <QWidget>

class QCheckBox;
class QCloseEvent;
class QComboBox;
class QFileSystemWatcher;
class QKeyEvent;
class QLabel;
class QLineEdit;
class QMouseEvent;
class QPushButton;
class QShowEvent;
class QSpinBox;
class QTimer;
class QWheelEvent;

namespace hl2::gui {

/// The picture area of the QSL card viewer: the current image scaled to fit, centred on black. Ctrl + wheel (or the zoom buttons and + / - keys) zooms in on the part
/// under the pointer, and a drag moves the zoomed card around.
class QslImageView : public QWidget {
    Q_OBJECT
public:
    explicit QslImageView(QWidget* parent = nullptr);
    /// keepZoom: the same card again (the folder was re-read), so a zoom and position the operator chose stay.
    void SetImage(const QImage& image, const QString& message = QString(), bool keepZoom = false);

    /// Text drawn directly under the card (the file name); empty = none, and the card has the whole area.
    void SetCaption(const QString& caption);
    [[nodiscard]] QRectF CaptionRect() const;   // where it is drawn (empty when there is none)
    [[nodiscard]] QRectF ImageRect() const;     // where the card is drawn
    void ZoomBy(double factor, const QPointF& anchor);   // anchor in this widget's pixels: that point of the card stays where it is
    void ZoomBy(double factor) { ZoomBy(factor, QPointF(width() / 2.0, height() / 2.0)); }
    void ResetZoom();
    [[nodiscard]] double Zoom() const { return _zoom; }
    [[nodiscard]] bool IsZoomed() const { return _zoom > 1.001; }

signals:
    void Next();
    void Previous();
    void DoubleClicked();
    void ZoomChanged(double zoom);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    [[nodiscard]] QRectF CardArea() const;   // the room for the card: everything but the line kept for the caption
    void ClampPan();
    QString _caption;

    QImage _image;
    QString _message;
    double _zoom = 1.0;   // 1 = the whole card fitted to the window
    QPointF _pan;         // the card centre's distance from the window centre, in pixels
    bool _dragging = false;
    QPoint _dragLast;
};

/// View > QSL Cards: a slide show of the QSL card pictures kept in a folder on the computer. Choose the folder once (it is remembered, and the show follows the folder:
/// pictures added or removed later appear without any step); the cards advance by themselves every few seconds or by hand (arrow keys, mouse wheel, the buttons);
/// full screen with F or a double-click, Esc to leave it. Plain pictures only (whatever Qt can read: JPEG, PNG, GIF, BMP, and so on).
/// A card is found for a callsign by the callsign in its file name (or in the name of a folder it is in), so the show can be narrowed with the Find box, and the logbook
/// opens it straight on the cards of a contact (ShowForCall).
class QslViewerWindow : public QWidget {
    Q_OBJECT
public:
    explicit QslViewerWindow(QWidget* parent = nullptr);

    /// The logbook asks for the card(s) of a contact: the show is narrowed to the files that carry this callsign, those that also carry the QSO date first.
    void ShowForCall(const QString& call, const QString& qsoDate);
    /// Automatic card show (the logbook's "Auto-show QSL card" tick, while a callsign is being typed): narrows the show to this callsign's cards and says whether
    /// there are any, so the caller can leave the window hidden when there is nothing to show.
    [[nodiscard]] bool ShowForCallIfCard(const QString& call);

protected:
    void showEvent(QShowEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    void ChooseFolder();
    void Rescan();
    void ApplyFilter(bool keepCurrent);
    void Step(int delta);
    void ShowCurrent();
    void SetPlaying(bool playing);
    void ToggleFullScreen();
    void UpdateZoomLabel();

    QPushButton* _folderButton = nullptr;
    QLabel* _folderLabel = nullptr;
    QCheckBox* _subfolders = nullptr;
    QComboBox* _order = nullptr;
    QSpinBox* _seconds = nullptr;
    QPushButton* _previous = nullptr;
    QPushButton* _play = nullptr;
    QPushButton* _next = nullptr;
    QPushButton* _fullScreenButton = nullptr;
    QLineEdit* _find = nullptr;
    QPushButton* _zoomOut = nullptr;
    QPushButton* _zoomIn = nullptr;
    QPushButton* _zoomFit = nullptr;
    QLabel* _zoomLabel = nullptr;
    QString _captionText;
    QWidget* _controls = nullptr;
    QslImageView* _view = nullptr;
    QTimer* _timer = nullptr;
    QTimer* _rescanTimer = nullptr;
    QFileSystemWatcher* _watcher = nullptr;

    QString _folder;
    QStringList _allFiles;   // every picture in the folder, in the chosen order
    QStringList _files;      // the ones shown: all of them, or those that match the Find box
    int _index = 0;
    bool _playing = false;
    bool _findWholeWord = false;   // the Find text came from the logbook: the callsign must stand on its own in the file name
    QString _dateHint;             // from the logbook: cards that carry this QSO date come first
    QImage _preloaded;
    QString _preloadedPath;
    QString _shownPath;
};

} // namespace hl2::gui
