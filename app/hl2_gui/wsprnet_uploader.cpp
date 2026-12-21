#include "wsprnet_uploader.hpp"

#include <cmath>

#include <QNetworkReply>
#include <QUrlQuery>

namespace hl2::gui {

namespace {
// http:// not https:// - confirmed from WSJT-X's own real wsprnet.cpp
// source (the base URL it builds requests against), not assumed.
constexpr const char* kWsprnetUrl = "http://wsprnet.org/post";
} // namespace

WsprnetUploader::WsprnetUploader(QObject* parent) : QObject(parent) {}

void WsprnetUploader::Upload(const WsprSpotToUpload& spot) {
    QUrl url(kWsprnetUrl);
    QUrlQuery query;
    query.addQueryItem("function", "wspr");
    query.addQueryItem("rcall", spot.myCall);
    query.addQueryItem("rgrid", spot.myGrid);
    query.addQueryItem("rqrg", QString::number(spot.dialFreqMhz, 'f', 6));
    query.addQueryItem("tqrg", QString::number(spot.theirFreqMhz, 'f', 6));
    query.addQueryItem("tcall", spot.theirCall);
    query.addQueryItem("tgrid", spot.theirGrid);
    // sig/drift reported as whole dB/Hz - matches real wsprd's own output
    // format (WSJT-X's own wsprnet.cpp reads these straight out of
    // wsprd's text output, which prints both as integers).
    query.addQueryItem("sig", QString::number(static_cast<int>(std::lround(spot.snrDb))));
    query.addQueryItem("dt", QString::number(spot.dtSeconds, 'f', 1));
    query.addQueryItem("drift", QString::number(static_cast<int>(std::lround(spot.driftHz))));
    query.addQueryItem("dbm", QString::number(spot.powerDbm));
    query.addQueryItem("date", spot.dateUtc);
    query.addQueryItem("time", spot.timeUtc);
    query.addQueryItem("version", "TransmissionOneSDR_0.1");
    query.addQueryItem("mode", QString::number(spot.mode)); // 2 = WSPR-2, 15 = WSPR-15
    url.setQuery(query);

    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::UserAgentHeader, "TransmissionOneSDR/0.1 (WSPR spot upload)");
    QNetworkReply* reply = _manager.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply] {
        reply->deleteLater();
        if (reply->error() != QNetworkReply::NoError) emit UploadFailed(reply->errorString());
    });
}

} // namespace hl2::gui
