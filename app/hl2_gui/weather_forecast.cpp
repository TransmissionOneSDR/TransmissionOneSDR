#include "weather_forecast.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <cmath>
#include <unordered_map>

namespace hl2::gui {
namespace {

// WMO weather-code table -
// https://open-meteo.com/en/docs's own documented WMO 4677 subset.
const std::unordered_map<int, const char*>& WmoTable() {
    static const std::unordered_map<int, const char*> table = {
        {0, "Clear"}, {1, "Mainly clear"}, {2, "Partly cloudy"}, {3, "Overcast"},
        {45, "Fog"}, {48, "Freezing fog"},
        {51, "Light drizzle"}, {53, "Drizzle"}, {55, "Heavy drizzle"},
        {56, "Freezing drizzle"}, {57, "Freezing drizzle"},
        {61, "Light rain"}, {63, "Rain"}, {65, "Heavy rain"},
        {66, "Freezing rain"}, {67, "Freezing rain"},
        {71, "Light snow"}, {73, "Snow"}, {75, "Heavy snow"}, {77, "Snow grains"},
        {80, "Rain showers"}, {81, "Rain showers"}, {82, "Heavy showers"},
        {85, "Snow showers"}, {86, "Snow showers"},
        {95, "Thunderstorm"}, {96, "Thunderstorm + hail"}, {99, "Thunderstorm + hail"},
    };
    return table;
}

int RoundToInt(double v) { return static_cast<int>(std::lround(v)); }

} // namespace

QString WmoCodeToText(int code) {
    const auto& table = WmoTable();
    auto it = table.find(code);
    return it != table.end() ? QString::fromLatin1(it->second) : QString::fromUtf8("\xE2\x80\x94"); // "—"
}

QString BuildOpenMeteoUrl(double latitude, double longitude) {
    return QString(
               "https://api.open-meteo.com/v1/forecast?latitude=%1&longitude=%2"
               "&current=temperature_2m,relative_humidity_2m,wind_speed_10m,weather_code"
               "&daily=weather_code,temperature_2m_max,temperature_2m_min"
               "&timezone=auto&forecast_days=4")
        .arg(latitude, 0, 'f', 6)
        .arg(longitude, 0, 'f', 6);
}

std::optional<WeatherData> ParseOpenMeteoResponse(const QByteArray& json) {
    QJsonParseError parseError{};
    QJsonDocument doc = QJsonDocument::fromJson(json, &parseError);
    if (parseError.error != QJsonParseError::NoError || !doc.isObject()) return std::nullopt;

    QJsonObject root = doc.object();
    QJsonObject current = root.value("current").toObject();
    QJsonObject daily = root.value("daily").toObject();
    // Guard against a malformed response -
    // Open-Meteo only omits these blocks on a malformed request.
    if (current.isEmpty() || daily.isEmpty()) return std::nullopt;

    WeatherData data;
    data.tempC = RoundToInt(current.value("temperature_2m").toDouble());
    data.desc = WmoCodeToText(current.value("weather_code").toInt());
    data.windKmh = RoundToInt(current.value("wind_speed_10m").toDouble());
    data.humidity = RoundToInt(current.value("relative_humidity_2m").toDouble());

    QJsonArray dates = daily.value("time").toArray();
    QJsonArray codes = daily.value("weather_code").toArray();
    QJsonArray his = daily.value("temperature_2m_max").toArray();
    QJsonArray los = daily.value("temperature_2m_min").toArray();
    for (int i = 0; i < dates.size(); ++i) {
        ForecastDay day;
        day.date = dates.at(i).toString();
        day.hiC = i < his.size() ? RoundToInt(his.at(i).toDouble()) : 0;
        day.loC = i < los.size() ? RoundToInt(los.at(i).toDouble()) : 0;
        day.desc = i < codes.size() ? WmoCodeToText(codes.at(i).toInt()) : QString();
        data.days.push_back(day);
    }
    return data;
}

} // namespace hl2::gui
