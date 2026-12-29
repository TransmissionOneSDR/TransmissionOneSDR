#pragma once

// The public receiver list at sdr-list.xyz, cut down to those the WebSDRs window can play. Everything in it was typed by
// strangers, so host names are checked and names are trimmed to plain short text.

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QRegularExpression>
#include <QString>

#include <algorithm>

namespace hl2::gui {

inline constexpr auto kReceiverListUrl = "https://sdr-list.xyz/api/v1/receivers";

struct PublicReceiver {
    QString name;
    QString country;
    QString address;   // host:port for the KiwiSDR way of connecting
    int users = 0;
    int maxUsers = 0;
};

/// UberSDR can answer as a KiwiSDR, on port 8073 and only where its owner has that switched on. Busiest first.
[[nodiscard]] inline QList<PublicReceiver> ParseReceiverList(const QByteArray& json) {
    static const QRegularExpression hostName("^[A-Za-z0-9](?:[A-Za-z0-9.-]{0,251}[A-Za-z0-9])?$");
    QList<PublicReceiver> receivers;
    if (json.size() > 2'000'000) return receivers;
    for (const auto& value : QJsonDocument::fromJson(json).array()) {
        const QJsonObject entry = value.toObject();
        const QString software = entry.value("software").toString();
        const bool uber = software.compare("UberSDR", Qt::CaseInsensitive) == 0;
        if (!uber && software.compare("KiwiSDR", Qt::CaseInsensitive) != 0) continue;
        const QString host = entry.value("hostname").toString().trimmed();
        const int port = uber ? 8073 : entry.value("port").toInt();
        if (!hostName.match(host).hasMatch() || port < 1 || port > 65535) continue;
        PublicReceiver receiver;
        receiver.name = entry.value("name").toString().simplified().left(70);
        if (receiver.name.isEmpty()) receiver.name = host;
        receiver.country = entry.value("location_country").toString().simplified().left(40);
        receiver.address = QString("%1:%2").arg(host).arg(port);
        receiver.users = std::max(0, entry.value("users").toInt());
        receiver.maxUsers = std::max(0, entry.value("max_users").toInt());
        receivers.append(receiver);
    }
    std::stable_sort(receivers.begin(), receivers.end(), [](const PublicReceiver& a, const PublicReceiver& b) { return a.users > b.users; });
    return receivers;
}

}  // namespace hl2::gui
