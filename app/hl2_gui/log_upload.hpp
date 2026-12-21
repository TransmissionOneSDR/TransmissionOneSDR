#pragma once

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

// Pure helpers for uploading logged QSOs to LoTW, Club Log and eQSL (2026-10-23). No network and no widgets here so they
// can be unit-tested; MainWindow does the actual posting / process launch.
namespace hl2::gui {

/// eQSL's ImportADIF wants the account name and password inside the ADIF header, before <EOH>.
/// `adif` is normal ADIF text (as written by hl2::logbook::ExportAdif); its own header is replaced.
[[nodiscard]] QString BuildEqslAdif(const QString& adif, const QString& user, const QString& password);

/// Parses the HTML eQSL answers with. Returns true when at least one record was added or was already there.
[[nodiscard]] bool ParseEqslReply(const QString& html, QString* message);

/// Form fields for Club Log's real-time API (realtime.php). `adif` holds exactly one record.
struct ClubLogField { QString name; QString value; };
[[nodiscard]] QList<ClubLogField> BuildClubLogFields(const QString& email, const QString& appPassword, const QString& callsign,
                                                     const QString& apiKey, const QString& adif);

/// Command line for TrustedQSL (tqsl.exe): sign the ADIF file with the given station location and upload it.
[[nodiscard]] QStringList BuildTqslArguments(const QString& adifPath, const QString& stationLocation);

/// Plain-words meaning of tqsl's exit code (0 = success).
[[nodiscard]] QString DescribeTqslExit(int exitCode);

/// Where TrustedQSL is normally installed; first existing path wins, empty if none found.
[[nodiscard]] QString FindTqslExecutable();

/// Removes the ADIF header (everything up to and including <EOH>), leaving the records.
[[nodiscard]] QString StripAdifHeader(const QString& adif);


/// ClusterDX (clusterdx.org) logbook sync: the same upload the ClusterDX Connector program does, with the contact in ClusterDX's own JSON form. The service keeps
/// a contact by its identifier, so sending one again (a retry) never makes a second entry.
struct ClusterDxQso {
    QString call;
    QString qsoDate;       // YYYYMMDD, UTC
    QString timeOn;        // HHMMSS, UTC
    QString grid;
    QString mode;
    QString rst;           // the report this station sent
    QString comment;
    QString stationCall;   // this station, part of the identifier
    double freqKhz = 0.0;
    double powerW = -1.0;  // negative = not logged
};
[[nodiscard]] QString ClusterDxDefaultUrl();
/// One change record for the sync call; an empty object (and `error` filled in) when the contact lacks something ClusterDX needs.
[[nodiscard]] QJsonObject BuildClusterDxChange(const ClusterDxQso& qso, bool autoSendEqsl, QString* error);
[[nodiscard]] QByteArray BuildClusterDxPushBody(const QString& deviceId, const QJsonArray& changes);
enum class ClusterDxResult { Accepted, Rejected, Unconfirmed };
/// Reads the service's answer for the contact with this identifier. `message` gets the service's reason for a rejection.
[[nodiscard]] ClusterDxResult ParseClusterDxReply(const QByteArray& body, const QString& uuid, QString* message);


/// ClusterDX spots. The spot calls live next to the sync call on the same server (/api/desktop/spots/...), so their addresses are worked out from the sync address.
[[nodiscard]] QString ClusterDxRelatedUrl(const QString& apiUrl, const QString& relativePath);
struct ClusterDxSpot {
    qint64 id = 0;
    QString dx;
    QString submitter;
    QString remarks;
    QString utc;         // HH:MM
    QString createdAt;   // yyyy-MM-dd HH:mm:ss
    double freqKhz = 0.0;
};
/// The spots in a spots/pull answer, and the number to ask "after" next time (`lastId`, left alone when the answer has none). Empty with `error` filled in when the
/// service says no.
[[nodiscard]] QList<ClusterDxSpot> ParseClusterDxSpots(const QByteArray& body, qint64* lastId, QString* error);
/// The body of a spots/push call: a station seen on a frequency.
[[nodiscard]] QByteArray BuildClusterDxSpotBody(const QString& dxCall, double freqKhz, const QString& remarks);
/// The answer to a spots/push call: whether it was accepted, and the service's own words either way.
[[nodiscard]] bool ParseClusterDxPushReply(const QByteArray& body, QString* message);


} // namespace hl2::gui
