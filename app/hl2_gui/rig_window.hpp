#pragma once

// View > Yaesu / Icom Radio (CAT): a traditional radio on its own USB cable. Frequency, mode, signal meter, transmit, and its
// audio through the computer. Nothing here touches the Hermes Lite 2.
//
// Transmit is guarded: it must be allowed each time the program starts, lasts only while the button is held, stops after three
// minutes, and is taken back when the window loses focus or closes, the radio stops answering, or the port fails.

#include "hl2/rigs/rig_protocol.hpp"

#include <QElapsedTimer>
#include <QMainWindow>

#include <atomic>
#include <memory>
#include <string>

class QCheckBox;
class QComboBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QSerialPort;
class QSpinBox;
class QTimer;

namespace hl2::audio {
class WasapiCapture;
class WasapiPlayer;
}

namespace hl2::gui {

class VfoDisplayWidget;

class RigWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit RigWindow(QWidget* parent = nullptr);
    ~RigWindow() override;

protected:
    void closeEvent(QCloseEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    [[nodiscard]] const hl2::rigs::Model& CurrentModel() const;
    void ModelChanged();
    void FillPorts();
    void FillSoundDevices();
    void ConnectOrDisconnect();
    void Connect();
    void Disconnect(const QString& why);
    void StartSound();
    void StopSound();
    void Send(const std::string& command);
    void Poll();
    void Read();
    void Key(bool on);

    std::unique_ptr<QSerialPort> _port;
    std::unique_ptr<hl2::rigs::Parser> _parser;
    int _civ = 0;
    hl2::rigs::Family _family = hl2::rigs::Family::Yaesu;
    hl2::rigs::Mode _plainMode = hl2::rigs::Mode::Usb;
    bool _data = false;
    QElapsedTimer _heard;      // since the radio last answered
    QElapsedTimer _unkeyed;    // since transmit was last taken back
    QString _soundProblem;     // why there is no sound, kept on show once the radio answers

    // The players are declared first, so that they outlive the captures which feed them.
    std::unique_ptr<hl2::audio::WasapiPlayer> _speaker;
    std::unique_ptr<hl2::audio::WasapiPlayer> _toRadio;
    std::unique_ptr<hl2::audio::WasapiCapture> _fromRadio;
    std::unique_ptr<hl2::audio::WasapiCapture> _microphone;
    std::atomic<bool> _keyed{false};

    QComboBox* _model = nullptr;
    QComboBox* _portName = nullptr;
    QComboBox* _baud = nullptr;
    QSpinBox* _address = nullptr;
    QPushButton* _connect = nullptr;
    VfoDisplayWidget* _frequency = nullptr;
    QComboBox* _mode = nullptr;
    QProgressBar* _meter = nullptr;
    QComboBox* _radioIn = nullptr;
    QComboBox* _radioOut = nullptr;
    QComboBox* _speakerChoice = nullptr;
    QComboBox* _micChoice = nullptr;
    QCheckBox* _allowTransmit = nullptr;
    QPushButton* _talk = nullptr;
    QLabel* _status = nullptr;
    QTimer* _pollTimer = nullptr;
    QTimer* _limitTimer = nullptr;
};

}  // namespace hl2::gui
