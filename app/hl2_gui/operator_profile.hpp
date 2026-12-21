#pragma once

#include <QSettings>
#include <QString>
#include <QStringList>

#include <vector>

// Operator Profile export/import, 2026-08-30 (user: cheap insurance
// against exactly the kind of registry surgery the same-day TX Monitor
// crash fix required - see main_window.cpp's OnTxMonitorSettingsChanged
// remarks for that real incident: binary-searching 39 top-level QSettings
// groups back in via individual reg exports/imports after quarantining
// the whole HKCU key). Bundles the ENTIRE live settings tree (TX
// Profiles, gradients, MIDI mappings, OC pin map, home QTH, everything
// else under HKCU\Software\Transmission One SDR\Transmission One SDR -
// renamed from 68CT080\NN-SDR-CPP23, see main.cpp's own
// setOrganizationName/MigrateSettingsFromOldAppName remarks) into one portable
// `.nnsdrprofile` file - a plain Qt IniFormat file under the hood, human-
// readable/diffable, not a registry-specific .reg export.
//
// CopyAllSettings is the actual copy loop, split out as its own pure-ish
// function (only depends on QSettings, no QFileDialog/QMessageBox) so it's
// unit testable against two temporary IniFormat files without touching
// the real registry - same "pure logic separate from the UI/dialog glue"
// split as weather_forecast.hpp's own remarks.
namespace hl2::gui {

/// Copies every key `from.allKeys()` returns into `to`, preserving each
/// value's real QVariant type (Qt's own IniFormat round-trips int/bool/
/// double/QByteArray/QStringList correctly, unlike a naive toString()
/// dump). Does NOT clear `to` first - importing into the live QSettings
/// only ever adds/overwrites keys the profile file actually contains, it
/// never deletes settings the profile doesn't mention.
/// Keys that are never copied in either direction (export or import): secrets such as the TCI
/// access token. Compared case-insensitively (the Windows registry is).
[[nodiscard]] bool IsSecretSettingKey(const QString& key);

/// Settings that only make sense on the PC they were saved on: audio/VAC device ids, the ASIO driver, the radio
/// network adapter, the last MIDI device and the serial ports of the amplifier and rotator. Importing a profile
/// from another computer can skip these (the app then falls back to its defaults for them).
[[nodiscard]] bool IsMachineSpecificSettingKey(const QString& key);

/// skipMachineSpecific = true leaves every IsMachineSpecificSettingKey key in `to` untouched.
void CopyAllSettings(QSettings& from, QSettings& to, bool skipMachineSpecific = false);

/// A folder whose data files travel inside a profile (voice keyer clips, WSPR call list, roger beeps).
/// `tag` names the folder inside the profile file so it can be restored to a different PC's path.
struct ProfileFileFolder {
    QString tag;
    QString dir;
    QStringList nameFilters;  // QDir wildcard filters, e.g. "*.wav"
};

/// Profile keys under this prefix hold embedded files, never settings: CopyAllSettings skips them.
[[nodiscard]] bool IsEmbeddedFileKey(const QString& key);

/// Number of real settings in `s` (embedded files excluded, secrets included).
[[nodiscard]] int CountSettings(const QSettings& s);

/// Stores every matching file (up to 64 MB each) of the folders in `profile` as base64. Returns the file count.
int EmbedFilesInProfile(QSettings& profile, const std::vector<ProfileFileFolder>& folders);

/// Writes the embedded files back into the folders (overwriting same-named files, creating folders). A file name
/// that tries to leave its folder is ignored. Returns the number of files restored.
int RestoreFilesFromProfile(QSettings& profile, const std::vector<ProfileFileFolder>& folders);

} // namespace hl2::gui
