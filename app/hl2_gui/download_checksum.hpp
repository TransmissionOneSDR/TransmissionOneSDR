#pragma once

#include <QByteArray>
#include <QCryptographicHash>
#include <QString>

// Integrity check for the downloaded models (2026-10-13, security audit: the multi-gigabyte speech, voice and translation models were
// accepted from the network with only a size check, so a tampered or damaged file would have been loaded by the native model readers).
// The SHA-256 is worked out WHILE the file downloads, chunk by chunk, so there is no second pass over a 7 GB file and no waiting at the end.
// Each catalog entry carries the file's published SHA-256; the downloaded file is kept only when they match.
namespace hl2::gui {

class DownloadChecksum {
public:
    void Reset() { _hash.reset(); }
    void Add(const QByteArray& chunk) { _hash.addData(chunk); }

    /// Lower-case hex of everything added so far. Call once, when the download has ended.
    [[nodiscard]] QString Hex() { return QString::fromLatin1(_hash.result().toHex()); }

    /// True when `actualHex` equals `expectedHex` (case-insensitive). An entry with no published checksum (null or empty) is not checked.
    [[nodiscard]] static bool Matches(const QString& actualHex, const char* expectedHex) {
        if (!expectedHex || !*expectedHex) return true;
        return actualHex.compare(QString::fromLatin1(expectedHex), Qt::CaseInsensitive) == 0;
    }

private:
    QCryptographicHash _hash{QCryptographicHash::Sha256};
};

} // namespace hl2::gui
