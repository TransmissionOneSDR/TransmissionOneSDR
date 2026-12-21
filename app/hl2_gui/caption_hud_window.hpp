#pragma once

#include <deque>
#include <functional>

#include <QString>
#include <QWidget>

class QTimer;

namespace hl2::gui {

/// Live Translation captions as subtitles over the waterfall (2026-10-21, user request): a see-through, click-through window laid over the
/// spectrum area of RX1, showing the last few captions with a dark outline and backing, fading out after a while. Settings are the
/// `captionHud/*` keys (on/off is the "Caption overlay" tick in Settings > Display > Windows and Startup).
class CaptionHudWindow : public QWidget {
public:
    /// `anchor` returns the spectrum-and-waterfall area the subtitles sit on (null while it is not on screen).
    CaptionHudWindow(std::function<QWidget*()> anchor, QWidget* parent);

    void AddCaption(const QString& text, const QString& original, bool uncertain);
    /// Re-reads the settings and shows or hides the overlay.
    void ApplySettings();
    /// Test aid and "Test" button: shows a sample caption.
    void ShowSample();
    /// For pictures and animations: the HUD's own clock, in ms (0 = the real one), so captions can be shown at chosen moments.
    void SetTestClock(qint64 ms) { _testClock = ms; update(); }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    struct Line {
        QString text;
        QString original;
        bool uncertain = false;
        qint64 addedMs = 0;
        bool right = false;   // bubbles: which side the bubble is on
    };
    void Tick();
    void UpdateGeometryAndVisibility();
    [[nodiscard]] QFont TextFont() const;

    std::function<QWidget*()> _anchor;
    std::deque<Line> _lines;
    QTimer* _timer = nullptr;
    int _raiseTicks = 0;

    bool _enabled = false;
    qint64 _testClock = 0;
    [[nodiscard]] qint64 Now() const;
    qint64 _sampleUntilMs = 0;   // a test caption shows even while the overlay is switched off, until this time
    [[nodiscard]] bool Active() const;
    int _maxLines = 2;
    int _seconds = 12;
    int _sizePercent = 120;
    bool _atTop = false;
    int _backingPercent = 45;
    bool _showOriginal = false;
    int _look = 0;   // 0 plain text, 1 speaker bubbles, 2 karaoke
};

} // namespace hl2::gui
