#include "spot_json.hpp"

#include <optional>

#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

#include "hl2/logbook/dxcc_lookup.hpp"

namespace hl2::gui {

QString SpotToJson(const hl2::dxcluster::Spot& spot, const std::string& colorHex) {
    QJsonObject obj;
    obj["dx"] = QString::fromStdString(spot.dx);
    obj["freqKhz"] = spot.freqKhz;
    obj["band"] = QString::fromStdString(spot.band);
    obj["mode"] = QString::fromStdString(spot.mode);
    obj["color"] = QString::fromStdString(colorHex);

    auto latLon = hl2::logbook::LookupLatLon(spot.dx, spot.band.empty() ? std::nullopt : std::optional<std::string>(spot.band));
    if (latLon.has_value()) {
        obj["lat"] = latLon->first;
        obj["lon"] = latLon->second;
    } else {
        obj["lat"] = QJsonValue();
        obj["lon"] = QJsonValue();
    }

    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
}

} // namespace hl2::gui
