#include "ntp_clock_check.hpp"

#include <QByteArray>
#include <QDateTime>
#include <QHostAddress>
#include <QTimer>
#include <QUdpSocket>
#include <memory>

namespace hl2::gui {

namespace {
constexpr qint64 kNtpToUnixSeconds = 2208988800LL; // seconds from 1900 to 1970
constexpr int kTimeoutMs = 4000;

// The server's transmit timestamp (bytes 40..47 of the reply) as seconds since 1970; negative if the reply is not usable.
double ServerTimeSeconds(const QByteArray& reply) {
    if (reply.size() < 48) return -1.0;
    auto be32 = [&](int at) {
        return (static_cast<quint32>(static_cast<quint8>(reply[at])) << 24) | (static_cast<quint32>(static_cast<quint8>(reply[at + 1])) << 16) |
               (static_cast<quint32>(static_cast<quint8>(reply[at + 2])) << 8) | static_cast<quint32>(static_cast<quint8>(reply[at + 3]));
    };
    const quint32 seconds = be32(40);
    const quint32 fraction = be32(44);
    if (seconds == 0) return -1.0; // an unsynchronised server answers with zeros
    return static_cast<double>(static_cast<qint64>(seconds) - kNtpToUnixSeconds) + static_cast<double>(fraction) / 4294967296.0;
}
} // namespace

void CheckClockAgainstNtp(QObject* parent, std::function<void(const ClockCheckResult&)> done) {
    auto* socket = new QUdpSocket(parent);
    auto* timer = new QTimer(socket);
    timer->setSingleShot(true);
    auto finished = std::make_shared<bool>(false);
    auto sentAtMs = std::make_shared<qint64>(0);

    auto finish = [socket, finished, done](ClockCheckResult result) {
        if (*finished) return;
        *finished = true;
        if (done) done(result);
        socket->deleteLater();
    };

    QObject::connect(socket, &QUdpSocket::readyRead, socket, [socket, sentAtMs, finish]() {
        while (socket->hasPendingDatagrams()) {
            QByteArray reply;
            reply.resize(static_cast<int>(socket->pendingDatagramSize()));
            socket->readDatagram(reply.data(), reply.size());
            const qint64 receivedMs = QDateTime::currentMSecsSinceEpoch();
            const double server = ServerTimeSeconds(reply);
            ClockCheckResult result;
            if (server < 0.0) {
                result.error = "the time server's answer could not be used";
            } else {
                // The server's time is closest to the middle of the round trip.
                const double localMid = (static_cast<double>(*sentAtMs) + static_cast<double>(receivedMs)) / 2000.0;
                result.ok = true;
                result.offsetSeconds = server - localMid;
            }
            finish(result);
            return;
        }
    });
    QObject::connect(timer, &QTimer::timeout, socket, [finish]() {
        ClockCheckResult result;
        result.error = "no answer from the time server - check the internet connection";
        finish(result);
    });
    QObject::connect(socket, &QUdpSocket::errorOccurred, socket, [finish](QAbstractSocket::SocketError) {
        ClockCheckResult result;
        result.error = "could not reach the time server";
        finish(result);
    });

    QByteArray request(48, '\0');
    request[0] = static_cast<char>(0x1B); // version 3, client mode
    QObject::connect(socket, &QUdpSocket::connected, socket, [socket, request, sentAtMs]() {
        *sentAtMs = QDateTime::currentMSecsSinceEpoch();
        socket->write(request);
    });
    socket->connectToHost("pool.ntp.org", 123);
    timer->start(kTimeoutMs);
}

QString DescribeClockCheck(const ClockCheckResult& result) {
    if (!result.ok) return "Clock check failed: " + result.error + ".";
    const double ms = result.offsetSeconds * 1000.0;
    const QString amount = QString::number(std::abs(ms), 'f', std::abs(ms) < 100 ? 0 : 0) + " ms";
    if (std::abs(ms) < 300) return "PC clock is accurate (within " + amount + ").";
    const QString direction = ms > 0 ? "slow" : "fast";
    if (std::abs(ms) < 1000) return "PC clock is " + amount + " " + direction + " - close to the limit; consider syncing it (Windows: Settings > Time & language > Date & time > Sync now).";
    return "PC clock is " + QString::number(std::abs(result.offsetSeconds), 'f', 1) + " s " + direction +
           " - too far out for WSPR, FT8 and FT4. Sync it (Windows: Settings > Time & language > Date & time > Sync now).";
}

} // namespace hl2::gui
