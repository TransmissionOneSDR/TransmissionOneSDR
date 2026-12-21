#pragma once

#include <QString>
#include <QWidget>

class QCheckBox;
class QLabel;
class QLineEdit;
class QSpinBox;

namespace hl2::gui {

class ObsMic;

// OBS microphone (2026-11-22, copied from Transmission Two SDR): keeps a microphone input in OBS Studio muted until the transmitter keys. The mic opens when you key up (PTT, TUNE, CW,
// the digital modes, the voice keyer, translated speech) and closes a moment after you unkey, so a live stream never carries the room while you listen. The engine is ObsMic (OBS's own
// WebSocket server, OBS Studio 28 and later, protocol 5); this window is its settings. The WebSocket password is kept encrypted for this Windows user (never in the settings file).
class ObsMicWindow : public QWidget {
    Q_OBJECT

public:
    ObsMicWindow(ObsMic& obs, QWidget* parent = nullptr);

    /// The password kept for OBS (empty when none), and the engine's start-up from the saved settings (the main window calls it once).
    [[nodiscard]] static QString StoredPassword();
    static bool StorePassword(const QString& password, QString* error);

private:
    ObsMic& _obs;
    QCheckBox* _enabled = nullptr;
    QLineEdit* _host = nullptr;
    QSpinBox* _port = nullptr;
    QLineEdit* _password = nullptr;
    QLineEdit* _input = nullptr;
    QSpinBox* _hold = nullptr;
    QLabel* _status = nullptr;
};

}  // namespace hl2::gui
