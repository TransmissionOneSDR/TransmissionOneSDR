#include "live_captions_window.hpp"

#include <QCloseEvent>
#include <QMenu>
#include <QSettings>
#include <QVBoxLayout>

#include "caption_board.hpp"
#include "theme.hpp"
#include "window_options_menu.hpp"
#include "window_placement.hpp"

namespace hl2::gui {

LiveCaptionsWindow::LiveCaptionsWindow(QWidget* parent) : QWidget(parent, Qt::Window) {
    setWindowTitle("Transmission One SDR Live Captions");
    MarkAsPanel(this);
    resize(640, 260);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    _board = new CaptionBoard(this);
    layout->addWidget(_board);
    EnableWindowOptionsMenu(this, {false, {}, {}, true, {}, {}, [this](QMenu& menu) { _board->AddOptionsMenu(menu); }});   // right-click: the caption options, close
    OfferHudInOptionsMenu(this, "livecaptions");
    RememberPlacement(this, "liveCaptionsWindow/geometry");
}

void LiveCaptionsWindow::closeEvent(QCloseEvent* event) {
    event->ignore();
    hide();
}

} // namespace hl2::gui
