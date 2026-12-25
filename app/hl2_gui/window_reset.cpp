#include "window_reset.hpp"

#include <QStringList>

namespace hl2::gui {

void OpenDefaultWindows(QSettings& settings) {
    for (const char* key : {"txMetersWindow/shown", "rxMetersWindow/shown", "gui/autoOpen_TX Meters", "gui/autoOpen_RX Meters"}) settings.setValue(key, true);
}

void SetFreshInstallMeters(QSettings& settings) {
    settings.setValue("txMeters/look", 0);   // TxMeterLook::Classic
    settings.setValue("rxMeters/look", 0);   // RxMeterLook::Classic
}

bool IsWindowLayoutSettingKey(const QString& key) {
    const auto starts = [&key](const char* prefix) { return key.startsWith(QLatin1String(prefix), Qt::CaseInsensitive); };
    if (starts("savedLayouts/")) return false;   // a reset clears where things are now, not the layouts saved by name
    // The custom HUDs and meter groups (their layout, places and looks) and that settings page's own state.
    if (starts("customMeters/") || starts("customMetersWindow/")) return true;
    // Which windows Settings opens at every start, and the parts of a receiver window that can be moved about.
    if (starts("gui/autoOpen_")) return true;
    static const QStringList kExact = {
        "mainWindow/dockState", "logo/x", "logo/y", "gui/spectrumWaterfallSplitter", "gui/spectrumWaterfallSplitter2",
        "gui/rx1ControlsOnSpectrum", "gui/rx2ControlsOnSpectrum",
    };
    if (kExact.contains(key, Qt::CaseInsensitive)) return true;
    if (key.endsWith(QLatin1String("/geometry"), Qt::CaseInsensitive)) return true;   // every saved window place and size
    // The other things a window remembers about itself. Only for groups named as windows: "tx/width" and the like are ordinary settings.
    const QString group = key.section(QLatin1Char('/'), 0, 0);
    if (!group.endsWith(QLatin1String("Window"), Qt::CaseInsensitive)) return false;
    static const QStringList kWindowLeaves = {"shown", "pos", "width", "height", "spectrumFloating", "spectrumPanelGeometry"};
    return kWindowLeaves.contains(key.section(QLatin1Char('/'), 1), Qt::CaseInsensitive);
}

namespace {
// Removes the settings `belongs` picks, copying them to `backup` first. -1: not asked for, or no backup could be made.
int RemoveRequested(QSettings& settings, QSettings* backup, const char* request, bool (*belongs)(const QString&)) {
    if (!settings.value(request, false).toBool()) return -1;
    QStringList chosen;
    for (const QString& key : settings.allKeys()) {
        if (belongs(key)) chosen << key;
    }
    if (backup && !chosen.isEmpty()) {
        backup->clear();   // the backup is of the latest reset only
        for (const QString& key : chosen) backup->setValue(key, settings.value(key));
        backup->sync();
        if (backup->status() != QSettings::NoError) return -1;   // without a backup nothing is removed; the request stays for the next start
    }
    for (const QString& key : chosen) settings.remove(key);
    settings.remove(request);
    return static_cast<int>(chosen.size());
}
} // namespace

int ApplyRequestedWindowReset(QSettings& settings, QSettings* backup) {
    const int removed = RemoveRequested(settings, backup, kWindowResetRequestKey, IsWindowLayoutSettingKey);
    if (removed < 0) return 0;
    OpenDefaultWindows(settings);
    settings.sync();
    return removed;
}

bool IsReceiveNoiseSettingKey(const QString& key) {
    const QString group = key.section(QLatin1Char('/'), 0, 0);
    if (group.compare(QLatin1String("rx"), Qt::CaseInsensitive) != 0 && group.compare(QLatin1String("rx2"), Qt::CaseInsensitive) != 0) return false;
    const QString rest = key.section(QLatin1Char('/'), 1);
    for (const char* prefix : {"nr", "nb1", "nb2", "nnr", "snb", "dfn", "expert/nnr", "expert/snb"}) {
        if (rest.startsWith(QLatin1String(prefix), Qt::CaseInsensitive)) return true;
    }
    return false;
}

int ApplyRequestedNoiseReset(QSettings& settings, QSettings* backup) {
    const int removed = RemoveRequested(settings, backup, kNoiseResetRequestKey, IsReceiveNoiseSettingKey);
    if (removed < 0) return 0;
    settings.sync();
    return removed;
}

} // namespace hl2::gui
