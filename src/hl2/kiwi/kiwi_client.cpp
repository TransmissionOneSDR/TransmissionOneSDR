#include "hl2/kiwi/kiwi_client.hpp"

#include <QDateTime>
#include <QUrl>
#include <cmath>

namespace hl2::kiwi {

KiwiClient::KiwiClient(QObject* parent) : QObject(parent) {
    _socket.setMaxAllowedIncomingMessageSize(1 << 20);
    _keepalive.setInterval(1000);
    _waterfall.setMaxAllowedIncomingMessageSize(1 << 20);
    connect(&_waterfall, &QWebSocket::connected, this, [this] { SendWaterfall(AuthCommand(_password)); });
    connect(&_waterfall, &QWebSocket::binaryMessageReceived, this, &KiwiClient::OnWaterfallFrame);
    _silence.setInterval(15000);
    _silence.setSingleShot(true);
    connect(&_keepalive, &QTimer::timeout, this, [this] {
        Send("SET keepalive");
        SendWaterfall("SET keepalive");
    });
    connect(&_silence, &QTimer::timeout, this, [this] { End("No reply from the receiver."); });
    connect(&_socket, &QWebSocket::connected, this, [this] {
        Send(AuthCommand(_password));
        _keepalive.start();
    });
    connect(&_socket, &QWebSocket::binaryMessageReceived, this, &KiwiClient::OnFrame);
    connect(&_socket, &QWebSocket::disconnected, this,
            [this] { End("The receiver closed the connection. Its owner may limit how long you can listen."); });
    connect(&_socket, &QWebSocket::errorOccurred, this, [this] { End("Could not connect: " + _socket.errorString()); });
}

void KiwiClient::Connect(const Address& address, const QString& password, const Tuning& tuning) {
    Disconnect();
    _tuning = tuning;
    _password = password;
    _open = true;
    QUrl url;
    url.setScheme("ws");
    url.setHost(address.host);
    url.setPort(address.port);
    const qint64 number = QDateTime::currentSecsSinceEpoch();
    url.setPath(QString("/%1/SND").arg(number));
    _silence.start();
    _socket.open(url);
    url.setPath(QString("/%1/W/F").arg(number));
    _waterfall.open(url);
}

void KiwiClient::Disconnect() {
    _open = false;
    _ready = false;
    _keepalive.stop();
    _silence.stop();
    _socket.abort();
    _waterfallReady = false;
    _calibration = -13;
    _waterfall.abort();
}

void KiwiClient::Tune(const Tuning& tuning) {
    _tuning = tuning;
    if (_ready) Send(TuneCommand(_tuning));
}

void KiwiClient::SetView(const View& view) {
    _view = view;
    if (_waterfallReady) SendWaterfall(ViewCommand(_view));
}

void KiwiClient::SendWaterfall(const QString& command) {
    if (_waterfall.state() == QAbstractSocket::ConnectedState) _waterfall.sendTextMessage(command);
}

void KiwiClient::OnWaterfallFrame(const QByteArray& frame) {
    if (!_open || frame.size() < 3) return;
    if (frame.startsWith("W/F")) {
        const auto line = ParseWaterfall(frame.mid(3), _calibration);
        if (!line.empty()) emit Waterfall(line);
        return;
    }
    if (!frame.startsWith("MSG")) return;
    const auto values = ParseMessage(frame.mid(4));
    if (values.contains("wf_cal")) _calibration = values.value("wf_cal").toInt();
    if (values.contains("wf_setup") && !_waterfallReady) {
        _waterfallReady = true;
        for (const QString& command : WaterfallSetup(_view)) SendWaterfall(command);
    }
}

void KiwiClient::Send(const QString& command) {
    if (_socket.state() == QAbstractSocket::ConnectedState) _socket.sendTextMessage(command);
}

void KiwiClient::End(const QString& why) {
    if (!_open) return;
    Disconnect();
    emit Ended(why);
}

void KiwiClient::OnFrame(const QByteArray& frame) {
    if (!_open || frame.size() < 3) return;
    _silence.start();
    if (frame.startsWith("SND")) {
        if (const auto sound = ParseSound(frame.mid(3))) emit Sound(sound->samples, sound->dbm, sound->overload);
        return;
    }
    if (!frame.startsWith("MSG")) return;
    const auto values = ParseMessage(frame.mid(4));
    if (const double hz = values.value("bandwidth").toDouble(); hz >= 1'000'000) emit BandwidthKnown(hz / 1000.0);
    if (values.contains("wf_cal")) _calibration = values.value("wf_cal").toInt();
    if (const int badp = values.value("badp").toInt(); badp != 0) return End(RefusalText(badp));
    if (values.contains("too_busy")) return End("All the receiver's channels are in use.");
    if (values.contains("down")) return End("The receiver says it is out of service.");
    if (values.contains("redirect")) return End("The receiver has moved. Its new address is " + values.value("redirect"));
    if (const int rate = values.value("audio_rate").toInt(); rate >= 8000 && rate <= 48000) {
        Send(QString("SET AR OK in=%1 out=44100").arg(rate));
        emit SoundStarted(rate);
    }
    if (values.contains("sample_rate") && !_ready) {
        _ready = true;
        for (const QString& command : SetupCommands(_tuning)) Send(command);
    }
}

} // namespace hl2::kiwi
