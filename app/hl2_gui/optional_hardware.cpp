#include "optional_hardware.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QStringList>

namespace hl2::gui {

namespace {
QString& OptionalMarkerOverride() {
    static QString dir;
    return dir;
}
} // namespace

void SetOptionalMarkerDirForTesting(const QString& dir) { OptionalMarkerOverride() = dir; }


QString OptionalDeviceKey(OptionalDevice device) {
    switch (device) {
        case OptionalDevice::Amplifier: return "amplifier";
        case OptionalDevice::AntennaSwitch: return "antennaSwitch";
        case OptionalDevice::AntennaTuner: return "antennaTuner";
        case OptionalDevice::Rotator: return "rotator";
    }
    return {};
}

namespace {

// Settings an earlier version saved when the operator really used the device.
QStringList LegacyUseKeys(OptionalDevice device) {
    switch (device) {
        case OptionalDevice::Amplifier: return {"amplifier/port", "amplifierWindow/shown"};
        case OptionalDevice::AntennaSwitch: return {"antennaSwitch/ip", "antennaSwitchWindow/shown"};
        case OptionalDevice::AntennaTuner: return {"atr1000Window/shown"};
        case OptionalDevice::Rotator: return {"rotator/port", "rotatorWindow/shown"};
    }
    return {};
}

} // namespace

namespace {

QDir MarkerDir() {
    return QDir(OptionalMarkerOverride().isEmpty() ? QCoreApplication::applicationDirPath() + "/optional" : OptionalMarkerOverride());
}

} // namespace

bool LoupedeckInstalled() {
    const QDir dir = MarkerDir();
    return !QFile::exists(dir.filePath("installed.txt")) || QFile::exists(dir.filePath("loupedeck.flag"));
}

bool OptionalDeviceEnabled(OptionalDevice device) {
    QSettings settings;
    const QString key = "hardware/" + OptionalDeviceKey(device);
    if (settings.contains(key)) return settings.value(key).toBool();

    for (const QString& legacy : LegacyUseKeys(device)) {
        const QVariant v = settings.value(legacy);
        if (v.isValid() && !v.toString().trimmed().isEmpty() && v.toString() != "false") return true;
    }

    const QDir optionalDir(OptionalMarkerOverride().isEmpty() ? QCoreApplication::applicationDirPath() + "/optional" : OptionalMarkerOverride());
    if (!QFile::exists(optionalDir.filePath("installed.txt"))) return true;   // no installer marker: show everything
    return QFile::exists(optionalDir.filePath(OptionalDeviceKey(device) + ".flag"));
}

void SetOptionalDeviceEnabled(OptionalDevice device, bool enabled) {
    QSettings().setValue("hardware/" + OptionalDeviceKey(device), enabled);
}

} // namespace hl2::gui
