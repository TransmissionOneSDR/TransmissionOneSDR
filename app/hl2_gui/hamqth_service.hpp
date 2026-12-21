#pragma once

#include <QObject>
#include <QString>

class QNetworkAccessManager;
class QNetworkReply;

namespace hl2::gui {

/// Callsign lookup via HamQTH.com's free XML API, 2026-09-28 (real
/// feature-audit gap: the logbook's Name field was manual-entry only,
/// with QRZ.com's own lookup API correctly ruled out earlier - see this
/// repo's CLAUDE.md - because it needs a paid Logbook Data subscription.
/// HamQTH is the free alternative: a plain registered account (no paid
/// tier) gets the same kind of callsign->name/QTH/grid lookup).
///
/// Real API shape (https://www.hamqth.com/developers.php):
/// 1. GET xml.php?u=USER&p=PASS -> <session><session_id>...</session_id></session>
///    (or <error>...</error> on bad credentials). A session_id is valid
///    for roughly an hour of inactivity per HamQTH's own docs - cached
///    here and only re-requested after a lookup fails with an
///    invalid-session error, not before every single lookup.
/// 2. GET xml.php?id=SESSION&callsign=CALL&prg=TransmissionOneSDR ->
///    <search>...<nick>NAME</nick><qth>CITY</qth><adr_country>COUNTRY</adr_country><grid>GRID</grid>...</search>
///    (or <error>Callsign not found</error>).
///
/// Credentials are the OPERATOR'S OWN HamQTH.com account (free to
/// register) - stored via QSettings (this app's own established
/// convention for every other saved credential, e.g. DX Cluster's own
/// saved login callsign), never sent anywhere except hamqth.com.
class HamQthService : public QObject {
    Q_OBJECT

public:
    explicit HamQthService(QObject* parent = nullptr);

    /// True once a username+password have been saved (Settings, via
    /// SetCredentials) - callers use this to grey out the Lookup button
    /// rather than let it silently fail with a confusing "not logged in"
    /// error on every click.
    [[nodiscard]] bool HasCredentials() const;
    void SetCredentials(const QString& username, const QString& password);
    [[nodiscard]] QString Username() const;
    [[nodiscard]] QString Password() const;

    /// Starts (or continues, if a session is already cached) a lookup for
    /// `callsign`. Fires exactly one of the two signals below,
    /// asynchronously - never blocks.
    void Lookup(const QString& callsign);

signals:
    /// name/qth/grid/country are whichever fields HamQTH actually
    /// returned - any of them can be empty (not every HamQTH member fills
    /// in every field of their own profile).
    void LookupSucceeded(const QString& callsign, const QString& name, const QString& qth, const QString& grid, const QString& country);
    void LookupFailed(const QString& callsign, const QString& reason);

private:
    void RequestSession(const QString& pendingCallsign);
    void RequestLookup(const QString& callsign);
    void OnSessionReply(QNetworkReply* reply, QString pendingCallsign);
    void OnLookupReply(QNetworkReply* reply, QString callsign);

    QNetworkAccessManager* _network = nullptr;
    QString _sessionId;
};

} // namespace hl2::gui
