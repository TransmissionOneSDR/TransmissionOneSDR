#include "solar_weather_parse.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>

namespace hl2::gui {

std::optional<double> ParseLatestKIndexKp(const QByteArray& json, std::optional<int>* outA) {
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isArray()) return std::nullopt;
    const QJsonArray arr = doc.array();
    if (arr.isEmpty()) return std::nullopt;
    const QJsonObject latest = arr.last().toObject(); // oldest-first array - the most recent reading is the last element
    if (!latest.contains("Kp")) return std::nullopt;
    if (outA && latest.contains("a_running")) *outA = latest.value("a_running").toInt();
    return latest.value("Kp").toDouble();
}

std::optional<double> ParseLatestSfiFlux(const QByteArray& json) {
    QJsonParseError parseError{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isArray()) return std::nullopt;
    const QJsonArray arr = doc.array();
    if (arr.isEmpty()) return std::nullopt;
    const QJsonObject latest = arr.first().toObject(); // newest-first array - the most recent reading is the first element
    if (!latest.contains("flux")) return std::nullopt;
    return latest.value("flux").toDouble();
}

} // namespace hl2::gui
