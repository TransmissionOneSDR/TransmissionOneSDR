#pragma once

#include <functional>
#include <vector>

#include <QDialog>
#include <QImage>

class QBoxLayout;
class QComboBox;
class QHideEvent;
class QLabel;
class QPushButton;
class QShowEvent;
class QTimer;

namespace hl2::gui {

class SpectrumWidget;
class Waterfall3DWidget;
class WaterfallWidget;
class WideViewBoard;

/// RX1's display choices, so that the wide view looks and behaves as the main screen does.
struct WideViewLook {
    bool peakHold = false, noiseFloor = false, waterfallAgc = true, threeD = false;
    float spectrumRangeDb = 70.0f;    // the height of the main spectrum's level scale
    float waterfallRangeDb = 50.0f;   // the main waterfall's colour span, used when its AGC is off
};

/// What the Wide Spectrum window needs from the radio.
struct WideViewLink {
    /// Asks for the wide view on or off. False: the main window is not connected to an SDRplay.
    std::function<bool(bool on)> want;
    /// True when a new frame has arrived: dB below full scale, lowest frequency first, `spanHz` wide around `centreHz`.
    std::function<bool(double& centreHz, double& spanHz, std::vector<float>& db)> take;
    std::function<double()> listeningMhz;
    std::function<void(double mhz)> tune;
    std::function<WideViewLook()> look;
    /// Gives a new 3D view RX1's style, camera, depth and the rest; also run again as those change.
    std::function<void(Waterfall3DWidget&)> style3D;
    /// The Scope button and its strip, as under the main spectrum.
    std::function<void(QBoxLayout*, QPushButton*)> addScope;
};

/// SDRplay only: the 5 MHz around what you are listening to, as a spectrum and a waterfall. Click a signal to hear it.
class WideViewWindow : public QDialog {
    Q_OBJECT
public:
    WideViewWindow(QWidget* parent, WideViewLink link);

protected:
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    void Tick();

    WideViewLink _link;
    WideViewBoard* _board = nullptr;
    QComboBox* _span = nullptr;
    QLabel* _state = nullptr;
    QTimer* _timer = nullptr;
    int _sinceAsked = 0;
};

} // namespace hl2::gui
