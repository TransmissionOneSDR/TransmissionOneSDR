#pragma once

#include <functional>
#include <map>
#include <vector>

#include <QElapsedTimer>

#include <QMainWindow>
#include <QRectF>
#include <QString>
#include <QWidget>

#include "loupedeck_layout.hpp"
#include "tuning_dial_window.hpp"   // DialFace and PaintDialFace

class QComboBox;
class QLabel;
class QTimer;


namespace hl2::gui {

/// A drawing of the Loupedeck CT with what each control does written on it. It only shows: nothing here changes the profile
/// or the radio. Hovering gives the full text; clicking a button that switches touch page switches the page shown.
class CtLayoutWidget : public QWidget {
public:
    explicit CtLayoutWidget(QWidget* parent = nullptr);

    void SetLayoutData(const CtLayout& layout);     // keeps the pages chosen where they still exist
    void Clear(const QString& message);
    void SetPages(int touch, int knobs, int wheel);
    [[nodiscard]] int TouchPage() const { return _touchPage; }
    [[nodiscard]] int KnobPage() const { return _knobPage; }
    [[nodiscard]] int WheelPage() const { return _wheelPage; }

    /// One drawn control: where it is (on the 640 x 640 drawing), what is written on it and what a hover says.
    struct Spot {
        QRectF area;
        QString cap;        // printed on the control itself, e.g. "Undo"
        QString text;       // what it does
        QString tip;
        int touchPage = -1;
        quint32 backColor = 0;  // the CT's own colours and label for it; 0 / empty = not saved
        quint32 textColor = 0;
        QString iconText;
    };
    [[nodiscard]] std::vector<Spot> Spots() const;

    std::function<void(int page)> touchPageClicked;

    [[nodiscard]] const CtLayout& LayoutData() const { return _layout; }
    /// The see-through look for a HUD: no filled panels, and the text edged so it reads over the spectrum.
    void SetSeeThrough(bool on);
    /// Shows whatever `source` is showing (profile, pages, lights, live dial). Does nothing if that has not changed.
    void Mirror(const CtLayoutWidget& source);
    /// What the CT's dial is showing now, as one of the T1 dial screens reports it (`screen` as in CtWheelPage::screen).
    /// Drawn on the big dial while that page is the one chosen. An empty screen name = no T1 dial screen is showing.
    void SetLiveDial(const QString& screen, const DialFace& face);
    [[nodiscard]] bool ShowingLiveDial() const;
    [[nodiscard]] const DialFace& LiveDialFace() const { return _liveFace; }
    /// Lights a control (its place in Spots()) for a moment, as when it is used on the CT.
    void Light(int spot, int forMs = kLitMs);
    [[nodiscard]] bool IsLit(int spot) const;
    [[nodiscard]] static int SpotFor(const CtUse& use);
    static constexpr int kLitMs = 1500;

    [[nodiscard]] QSize sizeHint() const override { return {760, 760}; }

protected:
    bool event(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    [[nodiscard]] double Scale() const;
    [[nodiscard]] QPointF ToDrawing(const QPointF& widgetPoint) const;
    [[nodiscard]] const Spot* SpotAt(const std::vector<Spot>& spots, const QPointF& widgetPoint) const;

    CtLayout _layout;
    bool _seeThrough = false;
    quint64 _revision = 1;          // goes up whenever what is drawn changes
    quint64 _mirrored = 0;
    void Changed();
    QString _liveScreen;
    DialFace _liveFace;
    std::map<int, qint64> _lit;     // spot -> when its light goes out, on _clock
    QElapsedTimer _clock;
    QTimer* _unlight = nullptr;
    QString _message;
    bool _have = false;
    int _touchPage = 0;
    int _knobPage = 0;
    int _wheelPage = 0;
};

/// View > Loupedeck CT Layout. Reads the profiles the Loupedeck software saves and follows changes to the one shown.
class LoupedeckLayoutWindow : public QMainWindow {
public:
    explicit LoupedeckLayoutWindow(QString profileFolder = DefaultCtProfileFolder(), QWidget* parent = nullptr);

    void Rescan();              // looks for the profiles again and reads the chosen one
    void CheckForChanges();     // re-reads it if the Loupedeck software has saved it since
    [[nodiscard]] CtLayoutWidget* Drawing() const { return _drawing; }
    /// A MIDI message T1 has received: lights the control that sends it, turning to its page if need be. A button being let
    /// go (a note with value 0) is ignored. `status` is the MIDI status byte.
    void MidiHeard(int status, int number, int value);
    [[nodiscard]] QString LastUsedText() const;
    /// The CT's dial screen as it is now. When the CT moves to another T1 dial screen the Dial page shown follows it.
    /// An empty screen name = no T1 dial screen is showing.
    void LiveDial(const QString& screen, const DialFace& face);
    void SelectTouchPage(int page);

protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    void LoadSelected();
    void FillPageBoxes(const CtLayout& layout);
    void PagesChosen();

    QString _folder;
    std::vector<CtProfileFile> _profiles;
    QString _followedScreen;
    void FollowLiveScreen();
    QDateTime _loadedModified;
    QString _loadedPath;
    QComboBox* _profileBox = nullptr;
    QComboBox* _touchBox = nullptr;
    QComboBox* _knobBox = nullptr;
    QComboBox* _wheelBox = nullptr;
    QLabel* _status = nullptr;
    QLabel* _lastUsed = nullptr;
    CtLayoutWidget* _drawing = nullptr;
    QTimer* _watch = nullptr;
};

} // namespace hl2::gui
