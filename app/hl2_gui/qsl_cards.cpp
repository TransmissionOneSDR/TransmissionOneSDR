#include "qsl_cards.hpp"

#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QImageReader>
#include <QRandomGenerator>

#include <algorithm>

namespace hl2::gui::qsl {

QStringList ImageFilters() {
    QStringList filters;
    for (const QByteArray& format : QImageReader::supportedImageFormats()) {
        const QString f = QString::fromLatin1(format).toLower();
        if (f == "svg" || f == "svgz" || f == "pdf") continue;   // not scanned pictures
        filters << "*." + f;
    }
    filters.removeDuplicates();
    return filters;
}

QStringList ListCards(const QString& folder, bool subfolders, int order) {
    QStringList files;
    if (folder.isEmpty() || !QDir(folder).exists()) return files;
    const QDirIterator::IteratorFlags flags = subfolders ? QDirIterator::Subdirectories : QDirIterator::NoIteratorFlags;
    QDirIterator it(folder, ImageFilters(), QDir::Files | QDir::Readable, flags);
    while (it.hasNext()) files << it.next();
    switch (order) {
    case 1:
        std::sort(files.begin(), files.end(), [](const QString& a, const QString& b) { return QFileInfo(a).lastModified() > QFileInfo(b).lastModified(); });
        break;
    case 2:
        for (int i = static_cast<int>(files.size()) - 1; i > 0; --i) std::swap(files[i], files[static_cast<int>(QRandomGenerator::global()->bounded(static_cast<quint32>(i + 1)))]);
        break;
    default:
        std::sort(files.begin(), files.end(), [](const QString& a, const QString& b) { return QString::compare(a, b, Qt::CaseInsensitive) < 0; });
    }
    return files;
}

QImage LoadCard(const QString& path) {
    QImageReader reader(path);
    reader.setAutoTransform(true);   // a photo taken sideways is turned upright
    return reader.read();
}

QString Normalised(const QString& text) {
    QString out;
    out.reserve(text.size());
    bool space = true;   // leading separators are dropped
    for (const QChar c : text.toUpper()) {
        if (c.isLetterOrNumber()) {
            out += c;
            space = false;
        } else if (!space) {
            out += ' ';
            space = true;
        }
    }
    return out.trimmed();
}

namespace {
QString NormalisedCardName(const QString& folder, const QString& path) {
    QString rel = folder.isEmpty() ? path : QDir(folder).relativeFilePath(path);
    const int dot = static_cast<int>(rel.lastIndexOf('.'));
    if (dot > 0) rel.truncate(dot);   // the extension is not part of the name
    return Normalised(rel);
}
} // namespace

QString BaseCall(const QString& call) {
    QString best;
    for (const QString& part : call.trimmed().toUpper().split('/', Qt::SkipEmptyParts)) {
        if (part.size() > best.size()) best = part;
    }
    return best;
}

bool CardMatches(const QString& folder, const QString& path, const QString& text, bool wholeWord) {
    const QString wanted = Normalised(text);
    if (wanted.isEmpty()) return true;
    const QString name = NormalisedCardName(folder, path);
    if (wholeWord) return (" " + name + " ").contains(" " + wanted + " ");
    return name.contains(wanted);
}

bool CardMentionsDate(const QString& folder, const QString& path, const QString& qsoDate) {
    if (qsoDate.size() != 8) return false;
    const QString name = NormalisedCardName(folder, path);
    const QString spaced = qsoDate.left(4) + " " + qsoDate.mid(4, 2) + " " + qsoDate.mid(6, 2);   // 2024-03-15 reads as "2024 03 15"
    return name.contains(qsoDate) || name.contains(spaced);
}

} // namespace hl2::gui::qsl
