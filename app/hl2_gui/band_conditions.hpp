#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QVector>

// Band Conditions (2026-09-26): the pure, QtCore-only part - reading the public solar / band-condition feed published by
// N0NBH (hamqsl.com) and turning it into plain-English advice. The service that fetches it is band_conditions_service.*; the propagation map page shows it as an overlay and voice control reads it out.
namespace hl2::gui {

struct BandCondition {
    QString band;        ///< "80m-40m", "30m-20m", "17m-15m", "12m-10m"
    bool night = false;
    QString condition;   ///< "Good", "Fair", "Poor" (as published)
};

struct VhfCondition {
    QString phenomenon;  ///< "E-Skip", "vhf-aurora"
    QString location;    ///< "europe", "north_america" ...
    QString status;      ///< "Band Closed", "50MHz ES", ...
};

struct SolarData {
    bool valid = false;
    QString source;          ///< who published it
    QString updated;         ///< as published, e.g. "26 Sep 2026 0736 GMT"
    QString solarFlux;
    QString aIndex;
    QString kIndex;
    QString sunspots;
    QString xray;
    QString solarWind;
    QString magneticField;
    QString geomagField;     ///< "QUIET", "ACTIVE", "STORM" ...
    QString signalNoise;     ///< "S3-S4"
    QVector<BandCondition> bands;
    QVector<VhfCondition> vhf;
};

/// Parses the feed. `valid` is false when the text is not a usable feed (empty, not XML, no band conditions).
[[nodiscard]] SolarData ParseSolarXml(const QByteArray& xml);

/// Good = 3, Fair = 2, Poor = 1, anything else (closed, unknown) = 0.
[[nodiscard]] int ConditionRank(const QString& condition);

/// The bands (as published groups) with the best condition for day or night, e.g. {"30m-20m", "17m-15m"} when both are Fair and
/// nothing is better. Empty when everything is Poor or unknown.
[[nodiscard]] QStringList BestBands(const SolarData& data, bool night);

/// One or two sentences of advice for the operator: which bands to try now, and a warning when the magnetic field is disturbed.
[[nodiscard]] QString BandAdvice(const SolarData& data, bool night);

/// What a K-index means in plain words ("quiet", "unsettled", "active", "storm"). Empty for a non-number.
[[nodiscard]] QString KIndexMeaning(const QString& kIndex);

/// The last answer the band-conditions service saved (empty / invalid when there is none yet); `fetchedAt` receives when it was fetched.
[[nodiscard]] SolarData LoadCachedSolarData(QDateTime* fetchedAt = nullptr);

/// True when it is night at the operator's home location (from the saved home location and the sun's position), or, with no home
/// location saved, by this computer's clock (before 07:00 or from 19:00).
[[nodiscard]] bool IsNightAtHome();

/// The JavaScript call that gives the propagation map page its band-conditions overlay: renderBandConditions({...}). `night` selects the
/// column to emphasise and the advice wording; `accent` / `accentLight` are the application's accent colours ("#rrggbb"). With no valid
/// data the call tells the page to show a "not available yet" note.
[[nodiscard]] QString BandConditionsToScript(const SolarData& data, bool night, const QString& accent, const QString& accentLight);

} // namespace hl2::gui
