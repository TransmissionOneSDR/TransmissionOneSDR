#pragma once

#include <QWidget>

class QCloseEvent;

namespace hl2::gui {

class CaptionBoard;

/// View > Live Captions (2026-12-09, user request): the live translation captions in a window of their own, with the same right-click options as the
/// other windows (the caption look, lines, seconds, text size, backing, test caption, close, Change to a HUD). Settings of the translation itself stay
/// in View > Live Translation.
class LiveCaptionsWindow : public QWidget {
    Q_OBJECT
public:
    explicit LiveCaptionsWindow(QWidget* parent = nullptr);
    [[nodiscard]] CaptionBoard* Board() const { return _board; }

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    CaptionBoard* _board = nullptr;
};

} // namespace hl2::gui
