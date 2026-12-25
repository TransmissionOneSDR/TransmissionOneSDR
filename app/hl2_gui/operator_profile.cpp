#include "operator_profile.hpp"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace hl2::gui {

bool IsSecretSettingKey(const QString& key) {
    // The TCI access token authenticates remote clients (and gates remote transmit). A profile is a
    // plain, human-readable file that gets shared and backed up, so it must never carry the token,
    // and importing someone else's profile must never overwrite the operator's own. The same goes for a token an older version
    // may have remembered for another PC (remoteRadio/token).
    return key.compare("tci/accessToken", Qt::CaseInsensitive) == 0 || key.compare("remoteRadio/token", Qt::CaseInsensitive) == 0 ||
           key.compare("qrz/logbookApiKey", Qt::CaseInsensitive) == 0 ||
           key.compare("stream/key", Qt::CaseInsensitive) == 0 ||
           key.compare("clublog/password", Qt::CaseInsensitive) == 0 || key.compare("clublog/apiKey", Qt::CaseInsensitive) == 0 ||
           key.compare("eqsl/password", Qt::CaseInsensitive) == 0 || key.compare("clusterdx/apiToken", Qt::CaseInsensitive) == 0 ||
           key.compare("logbook/hamqthPassword", Qt::CaseInsensitive) == 0;
}

bool IsMachineSpecificSettingKey(const QString& key) {
    static const QStringList kKeys = {
        "audio/inputDeviceId", "audio/outputDeviceId", "audio/rx2OutputDeviceId", "audio/asioDriverName",
        "vac/inputDeviceId",   "vac/outputDeviceId",   "vac2/inputDeviceId",      "vac2/outputDeviceId",
        "network/adapterId",   "midi/lastDeviceName", "midi/enabledDevices",  "amplifier/port",          "rotator/port",  "lotw/tqslPath",
    };
    for (const QString& k : kKeys) {
        if (key.compare(k, Qt::CaseInsensitive) == 0) return true;
    }
    return false;
}

// The one setting that names a program T1 starts. A settings file from someone else must not be able to name a different one.
static bool IsUnsafeProgramSetting(const QString& key, const QString& value) {
    if (key.compare("lotw/tqslPath", Qt::CaseInsensitive) != 0 || value.isEmpty()) return false;
    const QString path = QDir::fromNativeSeparators(value);
    return path.startsWith("//") || !QDir::isAbsolutePath(path) || QFileInfo(path).fileName().compare("tqsl.exe", Qt::CaseInsensitive) != 0;
}

void CopyAllSettings(QSettings& from, QSettings& to, bool skipMachineSpecific) {
    const QStringList keys = from.allKeys();
    for (const QString& key : keys) {
        if (IsSecretSettingKey(key) || IsEmbeddedFileKey(key)) continue;
        if (skipMachineSpecific && IsMachineSpecificSettingKey(key)) continue;
        if (IsUnsafeProgramSetting(key, from.value(key).toString())) continue;
        to.setValue(key, from.value(key));
    }
}

namespace {
constexpr auto kFilePrefix = "__files__/";
constexpr qint64 kMaxEmbeddedFileBytes = 64LL * 1024 * 1024;
} // namespace

bool IsEmbeddedFileKey(const QString& key) {
    return key.startsWith(kFilePrefix, Qt::CaseInsensitive);
}

int CountSettings(const QSettings& s) {
    int n = 0;
    for (const QString& key : s.allKeys()) {
        if (!IsEmbeddedFileKey(key)) ++n;
    }
    return n;
}

int EmbedFilesInProfile(QSettings& profile, const std::vector<ProfileFileFolder>& folders) {
    int count = 0;
    for (const ProfileFileFolder& folder : folders) {
        const QDir dir(folder.dir);
        for (const QFileInfo& info : dir.entryInfoList(folder.nameFilters, QDir::Files)) {
            if (info.size() > kMaxEmbeddedFileBytes) continue;
            QFile file(info.absoluteFilePath());
            if (!file.open(QIODevice::ReadOnly)) continue;
            profile.setValue(QString(kFilePrefix) + folder.tag + "/" + info.fileName(), QString::fromLatin1(file.readAll().toBase64()));
            ++count;
        }
    }
    return count;
}

int RestoreFilesFromProfile(QSettings& profile, const std::vector<ProfileFileFolder>& folders) {
    int count = 0;
    for (const ProfileFileFolder& folder : folders) {
        const QString prefix = QString(kFilePrefix) + folder.tag + "/";
        for (const QString& key : profile.allKeys()) {
            if (!key.startsWith(prefix, Qt::CaseInsensitive)) continue;
            const QString name = key.mid(prefix.size());
            // A plain file name only: no sub-folders, no "..", no drive letters.
            if (name.isEmpty() || name != QFileInfo(name).fileName() || name.contains(':') || name.startsWith('.')) continue;
            // Only the kinds of file an export puts in: a file from someone else must not be able to plant a program.
            if (!QDir::match(folder.nameFilters, name)) continue;
            QDir().mkpath(folder.dir);
            QFile out(QDir(folder.dir).filePath(name));
            if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) continue;
            out.write(QByteArray::fromBase64(profile.value(key).toString().toLatin1()));
            ++count;
        }
    }
    return count;
}

} // namespace hl2::gui
