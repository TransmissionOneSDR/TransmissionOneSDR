#pragma once

#include <QDateTime>
#include <QObject>

#include "band_conditions.hpp"

class QNetworkAccessManager;
class QNetworkReply;

namespace hl2::gui {

/// The band-condition figures (N0NBH / hamqsl.com), fetched politely and shared: the propagation map's overlay panel shows them and
/// voice control reads them out. There is one instance for the whole program. The last answer is saved, so it is available at once
/// after a restart; the feed is fetched at most once an hour automatically (it only changes about every three hours) and a forced
/// refresh at most once every five minutes. Nothing about the operator is sent.
class BandConditionsService : public QObject {
    Q_OBJECT

public:
    static BandConditionsService& Instance();

    /// The latest figures (saved copy until a fresh answer arrives); `valid` is false when nothing has ever been fetched.
    [[nodiscard]] SolarData Data();
    [[nodiscard]] QDateTime FetchedAt();

    /// Fetches when the saved copy is older than an hour (or, with `force`, older than five minutes). Updated() follows on success.
    void FetchIfNeeded(bool force = false);

signals:
    void Updated();
    void Failed(const QString& reason);

private:
    BandConditionsService();
    void LoadSaved();
    void OnFinished(QNetworkReply* reply);

    QNetworkAccessManager* _network = nullptr;
    SolarData _data;
    QDateTime _fetchedAt;
    bool _loaded = false;
    bool _fetching = false;
};

} // namespace hl2::gui
