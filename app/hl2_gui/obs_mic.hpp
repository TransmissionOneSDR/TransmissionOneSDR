#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QWebSocket>

namespace hl2::gui {

/// Keeps a microphone input in OBS Studio muted until the transmitter keys: the mic opens when you key up and closes a moment after you unkey, so a live stream never carries the room
/// while you listen. It talks to OBS's own WebSocket server (OBS Studio 28 and later: Tools > WebSocket Server Settings), protocol version 5, on this PC or another.
class ObsMic : public QObject {
    Q_OBJECT
public:
    struct Settings {
        bool enabled = false;
        QString host = "127.0.0.1";
        int port = 4455;
        QString input;      // the name of the audio input in OBS (for example "Mic/Aux")
        int holdMs = 700;   // how long the mic stays open after the transmitter unkeys (so the last word is not cut off)
        bool operator==(const Settings&) const = default;
    };
    [[nodiscard]] static Settings Load();
    static void Save(const Settings& settings);

    /// OBS WebSocket 5 authentication: base64(sha256(base64(sha256(password + salt)) + challenge)).
    [[nodiscard]] static QString AuthString(const QString& password, const QString& salt, const QString& challenge);

    explicit ObsMic(QObject* parent = nullptr);
    ~ObsMic() override;

    /// (Re)configures: connects when enabled (and keeps trying every few seconds), lets go of OBS when not. The mic is put back as it was when this connected.
    void Apply(const Settings& settings, const QString& password);
    /// The transmitter's state: true while it is keyed. Call it as often as you like.
    void SetKeyed(bool keyed);
    [[nodiscard]] bool Connected() const { return _identified; }
    [[nodiscard]] bool MicMuted() const { return _wantMuted; }
    [[nodiscard]] QString Status() const { return _status; }

signals:
    void StatusChanged(const QString& status);

private:
    void Connect();
    void OnText(const QString& text);
    void Send(int op, const QJsonObject& data);
    void Request(const QString& type, const QString& id, const QJsonObject& data);
    void Push();   // tell OBS what the mic should be now
    void Say(const QString& status);
    void Release();   // put the mic back as it was and close
    [[nodiscard]] QString PriorKey() const;

    QWebSocket _socket;
    QTimer _retry;
    QTimer _hold;
    Settings _settings;
    QString _password;
    bool _identified = false;
    bool _keyed = false;
    bool _wantMuted = true;
    bool _priorKnown = false;
    bool _priorMuted = false;
    QString _priorFor;   // PriorKey() when _priorMuted was read
    QString _status = "Off";
    int _requestSeq = 0;
};

}  // namespace hl2::gui
