#pragma once

#include <functional>

#include <QDialog>
#include <QImage>

#include "hl2/hf/listener.hpp"

class QComboBox;
class QLabel;
class QPlainTextEdit;
class QScrollArea;
class QTabWidget;

namespace hl2::gui {

/// Weather fax charts and NAVTEX warnings, decoded from RX1's audio while the window is open.
class HfWeatherWindow : public QDialog {
    Q_OBJECT
public:
    /// `tune` puts RX1 on that dial frequency, in USB.
    HfWeatherWindow(QWidget* parent, hl2::hf::Listener& listener, std::function<void(double mhz)> tune);

protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void Listen();    // the decoder that matches the tab in front
    void Collect();
    void ShowPicture();

    hl2::hf::Listener& _listener;
    std::function<void(double)> _tune;
    QTabWidget* _tabs = nullptr;
    QLabel* _picture = nullptr;
    QScrollArea* _scroll = nullptr;
    QPlainTextEdit* _text = nullptr;
    QLabel* _navtexState = nullptr;
    QImage _image;
    QImage _turned;   // _image with the left edge where the user put it
    int _lines = 0;
    int _shift = 0;   // where the left edge of the chart falls, in points
};

} // namespace hl2::gui
