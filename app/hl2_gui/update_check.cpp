#include "update_check.hpp"

#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>

#include <algorithm>

namespace hl2::gui {

bool IsValidRepoName(const QString& repo) {
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9._-]*/[A-Za-z0-9._-]+$"));
    return re.match(repo).hasMatch();
}

QUrl LatestReleaseApiUrl(const QString& repo) {
    if (!IsValidRepoName(repo)) return {};
    return QUrl(QStringLiteral("https://api.github.com/repos/%1/releases/latest").arg(repo));
}

LatestRelease ParseLatestRelease(const QByteArray& json) {
    LatestRelease out;
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    if (!doc.isObject()) return out;
    const QJsonObject o = doc.object();
    out.tag = o.value("tag_name").toString().trimmed();
    if (out.tag.isEmpty()) return out;
    out.name = o.value("name").toString().trimmed();
    QString notes = o.value("body").toString().trimmed();
    constexpr int kMaxNotes = 700;
    if (notes.size() > kMaxNotes) notes = notes.left(kMaxNotes).trimmed() + QStringLiteral("...");
    out.notes = notes;
    const QString url = o.value("html_url").toString();
    if (url.startsWith(QStringLiteral("https://github.com/"))) out.pageUrl = url;
    out.valid = true;
    return out;
}

namespace {
QList<int> Numbers(QString v) {
    v = v.trimmed();
    if (v.startsWith('v') || v.startsWith('V')) v.remove(0, 1);
    QList<int> parts;
    for (const QString& piece : v.split('.')) {
        int digits = 0;
        while (digits < piece.size() && piece[digits].isDigit()) ++digits;
        if (digits == 0) break;   // text instead of a number: the rest is not part of the version
        parts.push_back(piece.left(digits).toInt());
        if (digits < piece.size()) break;   // "3-beta": stop after the number
    }
    return parts;
}
}  // namespace

int CompareVersions(const QString& a, const QString& b) {
    QList<int> x = Numbers(a), y = Numbers(b);
    const int n = static_cast<int>(std::max(x.size(), y.size()));
    for (int i = 0; i < n; ++i) {
        const int p = i < x.size() ? x[i] : 0, q = i < y.size() ? y[i] : 0;
        if (p != q) return p < q ? -1 : 1;
    }
    return 0;
}

bool UpdateIsNewer(const QString& currentVersion, const QString& latestTag) {
    if (Numbers(latestTag).isEmpty()) return false;   // a tag that is not a version number tells nothing
    return CompareVersions(latestTag, currentVersion) > 0;
}

}  // namespace hl2::gui
