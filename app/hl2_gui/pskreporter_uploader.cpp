#include "pskreporter_uploader.hpp"

#include <QDateTime>
#include <QRandomGenerator>

#include <algorithm>
#include <cmath>

namespace hl2::gui {

namespace {
constexpr const char* kPskReporterHost = "report.pskreporter.info";
constexpr quint16 kPskReporterPort = 4739;
// ~5 minutes, randomized +-30s - the real protocol's own documented
// rule (see this class's own header remarks) is "no more than one every
// five minutes" with randomization so many clients don't all report on
// the same clock tick.
int RandomFlushIntervalMs() { return 270'000 + static_cast<int>(QRandomGenerator::global()->bounded(60'000)); }
} // namespace

PskReporterUploader::PskReporterUploader(QObject* parent) : QObject(parent) {
    _sessionId = QRandomGenerator::global()->generate();
    _flushTimer.setSingleShot(false);
    connect(&_flushTimer, &QTimer::timeout, this, &PskReporterUploader::FlushNow);
    _flushTimer.start(RandomFlushIntervalMs());

    _resolving = true;
    QHostInfo::lookupHost(kPskReporterHost, this, &PskReporterUploader::OnHostResolved);
}

void PskReporterUploader::SetReceiverInfo(const QString& callsign, const QString& grid) {
    _rxCall = callsign;
    _rxGrid = grid;
}

void PskReporterUploader::OnHostResolved(const QHostInfo& info) {
    _resolving = false;
    if (info.error() != QHostInfo::NoError || info.addresses().isEmpty()) {
        emit UploadFailed("Could not resolve " + QString(kPskReporterHost) + ": " + info.errorString());
        return;
    }
    _serverAddress = info.addresses().constFirst();
}

void PskReporterUploader::QueueSpot(const QString& call, double frequencyHz, int snrDb, const QString& mode,
                                      const QString& grid, qint64 flowStartUnixSeconds) {
    PskReporterSenderSpot spot;
    spot.call = call.toStdString();
    spot.frequencyHz = frequencyHz;
    spot.snrDb = snrDb;
    spot.mode = mode.toStdString();
    spot.grid = grid.toStdString();
    spot.flowStartUnixSeconds = flowStartUnixSeconds;
    // A station is heard again every other slot: each upload carries it once, as last heard.
    std::erase_if(_pending, [&spot](const PskReporterSenderSpot& queued) {
        return queued.call == spot.call && queued.mode == spot.mode && std::abs(queued.frequencyHz - spot.frequencyHz) < 100000.0;
    });
    _pending.push_back(std::move(spot));
    if (_pending.size() > kMaxPendingSpots) {
        _pending.erase(_pending.begin()); // drop the oldest - best-effort, same as the real protocol's own design
    }
}

void PskReporterUploader::FlushNow() {
    if (_pending.empty()) return; // nothing new since the last flush - real clients don't send an empty report either
    if (!_serverAddress) {
        // Not resolved yet (or a prior lookup failed) - try again rather
        // than silently losing this batch's worth of spots forever; they
        // stay queued either way.
        if (!_resolving) {
            _resolving = true;
            QHostInfo::lookupHost(kPskReporterHost, this, &PskReporterUploader::OnHostResolved);
        }
        return;
    }

    // A few dozen spots to a datagram, so that each stays small enough to cross the internet in one piece.
    for (size_t first = 0; first < _pending.size(); first += kSpotsPerPacket) {
        const auto begin = _pending.begin() + static_cast<std::ptrdiff_t>(first);
        const std::vector<PskReporterSenderSpot> batch(begin, begin + static_cast<std::ptrdiff_t>(std::min(kSpotsPerPacket, _pending.size() - first)));
        const auto packet = BuildPskReporterPacket(_rxCall.toStdString(), _rxGrid.toStdString(),
                                                     "TransmissionOneSDR 0.1", batch, ++_sequenceNumber, _sessionId,
                                                     QDateTime::currentSecsSinceEpoch());
        const qint64 sent =
            _socket.writeDatagram(reinterpret_cast<const char*>(packet.data()), static_cast<qint64>(packet.size()),
                                   *_serverAddress, kPskReporterPort);
        if (sent != static_cast<qint64>(packet.size())) {
            emit UploadFailed(_socket.errorString());
            break;
        }
    }
    _pending.clear(); // fire-and-forget either way - UDP has no acknowledgment to wait for, matching the real protocol
}

} // namespace hl2::gui
