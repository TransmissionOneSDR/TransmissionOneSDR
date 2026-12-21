#pragma once

#include <QNetworkAccessManager>
#include <QObject>
#include <QString>

// WSPRnet.org spot upload (2026-10-02, user: "WSPRnet/PSKReporter upload
// - upload your decoded WSPR/FT8 spots to the real worldwide propagation-
// reporting network"). A plain HTTP GET to wsprnet.org's own real "post"
// endpoint - same QNetworkAccessManager pattern weather_client.hpp/.cpp
// already uses, NOT FreeDV Reporter's own Socket.IO/WebSocket mechanism
// (confirmed by investigation that FreeDV Reporter's transport doesn't
// apply here - wsprnet.org is classic request/response HTTP).
//
// The exact field set/URL was verified against WSJT-X's own real
// wsprnet.cpp source (via its JTDX-project fork, same upload code) rather
// than guessed - sending malformed spots to a real, shared, public
// database other operators rely on for propagation data would be worse
// than not building this at all. See WsprSpotToUpload's own field
// comments for where each one maps to the real API's own query
// parameter.
namespace hl2::gui {

struct WsprSpotToUpload {
    QString myCall;           // rcall - the reporting (this) station's own callsign
    QString myGrid;           // rgrid
    double dialFreqMhz = 0.0; // rqrg - this receiver's own dial frequency, MHz
    QString theirCall;        // tcall - the decoded station
    QString theirGrid;        // tgrid
    double theirFreqMhz = 0.0; // tqrg - the decoded signal's own frequency (dial + tone offset), MHz
    int powerDbm = 0;          // dbm - the decoded station's OWN reported TX power
    double snrDb = 0.0;        // sig - hl2::wspr::ComputeWsprSnrAndDrift's own estimate, 2500 Hz reference bandwidth
    double dtSeconds = 0.0;    // dt
    double driftHz = 0.0;      // drift
    QString dateUtc;           // date, YYMMDD
    QString timeUtc;           // time, HHMM
    int mode = 2;              // mode: 2 for WSPR-2, 15 for WSPR-15
};

class WsprnetUploader : public QObject {
    Q_OBJECT
public:
    explicit WsprnetUploader(QObject* parent = nullptr);

    // Fire-and-forget, matching WSPRnet's own fire-and-forget design
    // (no retry, no delivery guarantee expected - the real wsprnet.org
    // service is itself best-effort). UploadFailed fires only for an
    // actual network/HTTP-level failure, not a parsed server response -
    // the real endpoint doesn't document a structured success/failure
    // body to parse.
    void Upload(const WsprSpotToUpload& spot);

signals:
    void UploadFailed(QString reason);

private:
    QNetworkAccessManager _manager;
};

} // namespace hl2::gui
