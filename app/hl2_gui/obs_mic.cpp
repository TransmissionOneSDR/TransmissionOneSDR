#include "obs_mic.hpp"

#include <algorithm>

#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QUrl>

namespace hl2::gui {

ObsMic::Settings ObsMic::Load() {
    QSettings s;
    Settings out;
    out.enabled = s.value("obs/enabled", false).toBool();
    out.host = s.value("obs/host", out.host).toString().trimmed();
    if (out.host.isEmpty()) out.host = "127.0.0.1";
    out.port = std::clamp(s.value("obs/port", out.port).toInt(), 1, 65535);
    out.input = s.value("obs/input").toString().trimmed();
    out.holdMs = std::clamp(s.value("obs/holdMs", out.holdMs).toInt(), 0, 5000);
    return out;
}

void ObsMic::Save(const Settings& in) {
    QSettings s;
    s.setValue("obs/enabled", in.enabled);
    s.setValue("obs/host", in.host.trimmed());
    s.setValue("obs/port", in.port);
    s.setValue("obs/input", in.input.trimmed());
    s.setValue("obs/holdMs", in.holdMs);
}

QString ObsMic::AuthString(const QString& password, const QString& salt, const QString& challenge) {
    const auto secret = QCryptographicHash::hash((password + salt).toUtf8(), QCryptographicHash::Sha256).toBase64();
    return QString::fromLatin1(QCryptographicHash::hash(secret + challenge.toUtf8(), QCryptographicHash::Sha256).toBase64());
}

ObsMic::ObsMic(QObject* parent) : QObject(parent) {
    _retry.setInterval(5000);
    connect(&_retry, &QTimer::timeout, this, [this] {
        if (_settings.enabled && !_identified && _socket.state() == QAbstractSocket::UnconnectedState) Connect();
    });
    _hold.setSingleShot(true);
    connect(&_hold, &QTimer::timeout, this, [this] {
        _keyed = false;
        Push();
    });
    _socket.setMaxAllowedIncomingMessageSize(1024 * 1024);   // OBS only ever sends this app small replies
    _socket.setMaxAllowedIncomingFrameSize(1024 * 1024);
    connect(&_socket, &QWebSocket::textMessageReceived, this, [this](const QString& text) { OnText(text); });
    connect(&_socket, &QWebSocket::connected, this, [this] { Say("Connected, signing in..."); });
    connect(&_socket, &QWebSocket::disconnected, this, [this] {
        _identified = false;
        if (_settings.enabled) Say("OBS is not reachable; trying again...");
    });
    connect(&_socket, &QWebSocket::errorOccurred, this, [this](QAbstractSocket::SocketError) {
        if (_settings.enabled) Say("Cannot reach OBS (" + _socket.errorString() + "); trying again...");
    });
}

ObsMic::~ObsMic() { Release(); }

// Which OBS and which input the remembered mute state belongs to.
QString ObsMic::PriorKey() const { return QString("%1:%2/%3").arg(_settings.host).arg(_settings.port).arg(_settings.input); }

void ObsMic::Say(const QString& status) {
    if (status == _status) return;
    _status = status;
    emit StatusChanged(status);
}

void ObsMic::Apply(const Settings& settings, const QString& password) {
    const bool changed = !(settings == _settings) || password != _password;
    const bool wasEnabled = _settings.enabled;
    if (wasEnabled && (!settings.enabled || changed)) Release();   // the old connection lets the mic go first
    _settings = settings;
    _password = password;
    if (!settings.enabled) {
        _retry.stop();
        Say("Off");
        return;
    }
    if (!_retry.isActive()) _retry.start();
    if (changed || !_identified) Connect();
}

void ObsMic::Connect() {
    if (_socket.state() != QAbstractSocket::UnconnectedState) _socket.abort();
    _identified = false;
    Say("Connecting to OBS...");
    _socket.open(QUrl(QString("ws://%1:%2").arg(_settings.host).arg(_settings.port)));
}

void ObsMic::Release() {
    _hold.stop();
    if (_identified && _priorKnown && !_settings.input.isEmpty()) {   // the mic goes back to how OBS had it
        Request("SetInputMute", "restore", {{"inputName", _settings.input}, {"inputMuted", _priorMuted}});
        _socket.flush();
        _priorKnown = false;   // given back; if the link was down it stays remembered for the next connection
    }
    _identified = false;
    if (_socket.state() != QAbstractSocket::UnconnectedState) _socket.close();
}

void ObsMic::SetKeyed(bool keyed) {
    if (keyed) {
        _hold.stop();
        if (_keyed) return;
        _keyed = true;
        Push();
        return;
    }
    if (!_keyed || _hold.isActive()) return;
    if (_settings.holdMs <= 0) {
        _keyed = false;
        Push();
    } else {
        _hold.start(_settings.holdMs);
    }
}

void ObsMic::Send(int op, const QJsonObject& data) {
    QJsonObject message;
    message["op"] = op;
    message["d"] = data;
    _socket.sendTextMessage(QString::fromUtf8(QJsonDocument(message).toJson(QJsonDocument::Compact)));
}

void ObsMic::Request(const QString& type, const QString& id, const QJsonObject& data) {
    QJsonObject d;
    d["requestType"] = type;
    d["requestId"] = id + "#" + QString::number(++_requestSeq);
    d["requestData"] = data;
    Send(6, d);
}

void ObsMic::Push() {
    _wantMuted = !_keyed;
    if (!_settings.enabled || !_identified || _settings.input.isEmpty()) return;
    Request("SetInputMute", "mute", {{"inputName", _settings.input}, {"inputMuted", _wantMuted}});
}

void ObsMic::OnText(const QString& text) {
    const QJsonObject message = QJsonDocument::fromJson(text.toUtf8()).object();
    const int op = message["op"].toInt(-1);
    const QJsonObject d = message["d"].toObject();
    if (op == 0) {   // Hello: sign in (with the password when OBS asks for one)
        QJsonObject identify{{"rpcVersion", 1}, {"eventSubscriptions", 0}};
        if (d.contains("authentication")) {
            const QJsonObject auth = d["authentication"].toObject();
            if (_password.isEmpty()) {
                Say("OBS asks for a password: enter the one set in OBS's WebSocket Server Settings.");
                return;
            }
            identify["authentication"] = AuthString(_password, auth["salt"].toString(), auth["challenge"].toString());
        }
        Send(1, identify);
    } else if (op == 2) {   // Identified
        _identified = true;
        if (_settings.input.isEmpty()) {
            Say("Connected to OBS: enter the name of your microphone input.");
            return;
        }
        Say("Connected to OBS");
        // After a dropped link OBS may still have the mute this program set, so the state read the first time is kept.
        if (_priorKnown && _priorFor == PriorKey()) {
            Push();
        } else {
            _priorKnown = false;
            Request("GetInputMute", "prior", {{"inputName", _settings.input}});   // how OBS has the mic now, to put it back afterwards
        }
    } else if (op == 7) {   // a request's answer
        const QString id = d["requestId"].toString();
        const QJsonObject status = d["requestStatus"].toObject();
        const bool ok = status["result"].toBool();
        if (id.startsWith("prior#")) {
            if (ok) {
                _priorMuted = d["responseData"].toObject()["inputMuted"].toBool();
                _priorKnown = true;
                _priorFor = PriorKey();
                Push();   // (the mic is closed until the transmitter keys)
            } else {
                Say("OBS has no input called \"" + _settings.input + "\" (" + status["comment"].toString() + ").");
            }
        } else if (id.startsWith("mute#")) {
            if (!ok) Say("OBS would not change the mic: " + status["comment"].toString());
            else Say(_wantMuted ? "Connected to OBS: mic closed" : "Connected to OBS: mic open (transmitting)");
        }
    }
}

}  // namespace hl2::gui
