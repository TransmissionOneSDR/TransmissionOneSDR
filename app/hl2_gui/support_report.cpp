#include "support_report.hpp"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>

namespace hl2::gui {

QString FindShippedDocument(const QString& fileName, const QString& applicationDir) {
    QStringList candidates;
    const QDir app(applicationDir);
    candidates << app.filePath("../docs/" + fileName) << app.filePath("docs/" + fileName);
    // A build tree: walk up looking for docs/public.
    QDir walk(applicationDir);
    for (int i = 0; i < 8 && walk.cdUp(); ++i) candidates << walk.filePath("docs/public/" + fileName);
    for (const QString& candidate : candidates) {
        const QFileInfo info(candidate);
        if (info.exists() && info.isFile()) return info.canonicalFilePath();
    }
    return {};
}

QString SanitizeLogLine(const QString& line) {
    QString out = line;
    static const QRegularExpression quoted(R"("[^"]*")");
    out.replace(quoted, R"("...")");
    static const QRegularExpression ipv4(R"(\b\d{1,3}\.\d{1,3}\.\d{1,3}\.\d{1,3}\b)");
    out.replace(ipv4, "x.x.x.x");
    static const QRegularExpression email(R"([A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,})");
    out.replace(email, "(email removed)");
    static const QRegularExpression userPath(R"(([A-Za-z]:[\\/]Users[\\/])[^\\/\s]+)", QRegularExpression::CaseInsensitiveOption);
    out.replace(userPath, R"(\1<user>)");
    return out;
}

QString BuildDiagnosticReport(const DiagnosticInfo& info) {
    QString text;
    text += "Transmission One SDR - diagnostic report\n";
    text += "=========================================\n";
    text += "Version: " + info.appVersion + "\n";
    if (!info.buildInfo.isEmpty()) text += "Build: " + info.buildInfo + "\n";
    const QString description = info.userDescription.trimmed();
    text += "\nThis file was saved on this computer and has not been sent anywhere. " + QString(description.isEmpty() ? "It contains no callsign, location, IP address or\n"
            "anything said on the air." : "Apart from the description below (which is exactly what\nthe sender typed), it contains no callsign, location, IP address or anything said on the air.") + " You decide whether to share it.\n\n";
    if (!description.isEmpty()) {
        text += "-- What happened (written by the person sending this) --\n" + description + "\n\n";
    }
    text += "-- System and settings --\n";
    for (const QString& fact : info.facts) text += fact + "\n";
    text += "\n-- Recent activity log --\n";
    if (info.logLines.isEmpty()) text += "(nothing logged yet)\n";
    for (const QString& line : info.logLines) text += line + "\n";
    return text;
}

} // namespace hl2::gui
