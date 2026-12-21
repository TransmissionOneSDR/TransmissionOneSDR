#pragma once

#include <optional>
#include <vector>

#include <QHostAddress>
#include <QHostInfo>
#include <QObject>
#include <QString>
#include <QTimer>
#include <QUdpSocket>

#include "pskreporter_packet.hpp"

// PSK Reporter spot upload (2026-10-02, user: "upload your decoded WSPR/
// FT8 spots to the real worldwide propagation-reporting network") - the
// FT8/FT4 counterpart to this session's own WsprnetUploader. Thin
// QUdpSocket wrapper around pskreporter_packet.hpp's own pure byte
// encoder (verified byte-for-byte against WSJT-X's own real source - see
// that header's own citation).
//
// Batches queued decodes and flushes on a randomized ~5-minute timer
// rather than sending per-decode, matching the real protocol's own
// documented rule ("datagrams should be sent at a rate of no more than
// one every five minutes", with randomization "to prevent synchronized
// reporting" - both taken directly from PSK Reporter's own developer
// documentation, not assumed).
namespace hl2::gui {

class PskReporterUploader : public QObject {
    Q_OBJECT
public:
    explicit PskReporterUploader(QObject* parent = nullptr);

    void SetReceiverInfo(const QString& callsign, const QString& grid);

    // Queues one decode for the next batch flush - never sends
    // immediately (see this class's own header remarks on why).
    void QueueSpot(const QString& call, double frequencyHz, int snrDb, const QString& mode, const QString& grid,
                   qint64 flowStartUnixSeconds);

signals:
    void UploadFailed(QString reason);

private:
    void FlushNow();
    void OnHostResolved(const QHostInfo& info);

    QUdpSocket _socket;
    QTimer _flushTimer;
    std::optional<QHostAddress> _serverAddress; // resolved lazily, cached - see FlushNow's own remarks
    bool _resolving = false;

    QString _rxCall;
    QString _rxGrid;
    uint32_t _sequenceNumber = 0;
    uint32_t _sessionId = 0; // random, chosen once at construction - the real protocol's own "observation domain ID"

    // Capped rather than unbounded - WSPR/FT8/FT4 decode cadence (one
    // per 15s-2min per mode) means this should rarely matter in
    // practice, but a very busy multi-mode session shouldn't be able to
    // grow this forever between flushes.
    static constexpr size_t kMaxPendingSpots = 400;   // five minutes of a busy band, each station once
    static constexpr size_t kSpotsPerPacket = 30;
    std::vector<PskReporterSenderSpot> _pending;
};

} // namespace hl2::gui
