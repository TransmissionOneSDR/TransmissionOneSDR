#pragma once

#include <deque>

#include <QString>
#include <QWidget>

class QMenu;
class QTimer;

namespace hl2::gui {

/// The live captions drawn as a board (2026-12-09, user request: the captions get a window and a HUD of their own, like everything else): the last few
/// captions as plain centred text, speaker bubbles or karaoke, fading out after a while. Used by the Live Captions window (a dark panel) and by the
/// Live Captions HUD (no fill but the backing). The options are the `captionHud/*` keys (lines, seconds, size, backing, showOriginal, look), re-read
/// about once a second, so a change in the window is seen by the HUD.
class CaptionBoard : public QWidget {
    Q_OBJECT
public:
    explicit CaptionBoard(QWidget* parent = nullptr);

    void AddCaption(const QString& text, const QString& original, bool uncertain);
    /// A sample caption (the menu's "Show a test caption").
    void ShowSample();
    /// Re-reads the saved options.
    void ReloadSettings();
    /// On a HUD: no panel fill, the text sits at the top, and the board does not say what it is waiting for.
    void SetHudMode(bool on) { _hud = on; update(); }
    /// For pictures: the board's own clock in ms (0 = the real one).
    void SetTestClock(qint64 ms) { _testClock = ms; update(); }
    /// The options of the board as menu items (look, lines, seconds, size, backing, original text, test caption), put into `menu`.
    void AddOptionsMenu(QMenu& menu);
    [[nodiscard]] int LineCount() const { return static_cast<int>(_lines.size()); }

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    struct Line {
        QString text;
        QString original;
        bool uncertain = false;
        qint64 addedMs = 0;
        bool right = false;   // bubbles: which side the bubble is on
    };
    void Tick();
    void Trim();
    [[nodiscard]] int BlockHeight() const;
    [[nodiscard]] QFont TextFont() const;
    [[nodiscard]] qint64 Now() const;

    std::deque<Line> _lines;
    QTimer* _timer = nullptr;
    int _tick = 0;
    bool _hud = false;
    qint64 _testClock = 0;
    int _maxLines = 4;
    int _seconds = 20;
    int _sizePercent = 120;
    int _backingPercent = 45;
    bool _showOriginal = false;
    int _look = 0;   // 0 plain text, 1 speaker bubbles, 2 karaoke
};

} // namespace hl2::gui
