#include "saved_layouts.hpp"

#include <QVariant>

#include "window_reset.hpp"

namespace hl2::gui {
namespace {
constexpr const char* kStore = "savedLayouts";
constexpr const char* kSaveRequest = "layoutRequest/saveAs";
constexpr const char* kApplyRequest = "layoutRequest/apply";
constexpr const char* kImported = "layoutRequest/imported";

QString StoreKey(const QString& name) { return QLatin1String(kStore) + QLatin1Char('/') + name; }
} // namespace

bool IsSavedLayoutKey(const QString& key) {
    if (key.startsWith(QLatin1String("savedLayouts/"), Qt::CaseInsensitive)) return false;
    // Of the custom meters only where and how each group is shown ("customMeters/group..."), never the list of what is in them.
    if (key.startsWith(QLatin1String("customMeters/"), Qt::CaseInsensitive))
        return key.startsWith(QLatin1String("customMeters/group"), Qt::CaseInsensitive);
    for (const char* extra : {"gui/interfaceStyle", "dialWindow/columns", "dialWindow/look", "mainWindow/screen"}) {
        if (key.compare(QLatin1String(extra), Qt::CaseInsensitive) == 0) return true;
    }
    return IsWindowLayoutSettingKey(key);
}

QString CleanLayoutName(const QString& name) {
    QString clean = name.simplified().left(40).trimmed();
    clean.replace(QLatin1Char('/'), QLatin1Char('-'));
    clean.replace(QLatin1Char('\\'), QLatin1Char('-'));
    return clean;
}

QStringList SavedLayoutNames(QSettings& settings) {
    settings.beginGroup(QLatin1String(kStore));
    QStringList names = settings.childKeys();
    settings.endGroup();
    names.sort(Qt::CaseInsensitive);
    return names;
}

void DeleteSavedLayout(QSettings& settings, const QString& name) {
    const QString clean = CleanLayoutName(name);
    if (!clean.isEmpty()) settings.remove(StoreKey(clean));   // (an empty name would remove the whole store)
}

void RequestSaveLayout(QSettings& settings, const QString& name) { settings.setValue(kSaveRequest, CleanLayoutName(name)); }

void RequestApplyLayout(QSettings& settings, const QString& name) { settings.setValue(kApplyRequest, CleanLayoutName(name)); }

void RequestImportedLayout(QSettings& from, QSettings& settings) {
    QVariantMap values;
    for (const QString& key : from.allKeys()) {
        if (IsSavedLayoutKey(key) || key.compare(QLatin1String("radio/lastFrequencyMhz"), Qt::CaseInsensitive) == 0) values.insert(key, from.value(key));
    }
    settings.setValue(kImported, values);
}

void RunLayoutRequest(QSettings& settings) {
    const QVariantMap imported = settings.value(kImported).toMap();
    settings.remove(kImported);
    for (auto it = imported.cbegin(); it != imported.cend(); ++it) settings.setValue(it.key(), it.value());
    const QString saveAs = settings.value(kSaveRequest).toString();
    const QString apply = settings.value(kApplyRequest).toString();
    settings.remove(kSaveRequest);
    settings.remove(kApplyRequest);
    if (!saveAs.isEmpty()) {
        QVariantMap layout;
        for (const QString& key : settings.allKeys()) {
            if (IsSavedLayoutKey(key)) layout.insert(key, settings.value(key));
        }
        settings.setValue(StoreKey(saveAs), layout);
    }
    if (!apply.isEmpty()) {
        const QVariantMap layout = settings.value(StoreKey(apply)).toMap();
        if (layout.isEmpty()) return;   // nothing to apply: the windows stay as they are
        for (const QString& key : settings.allKeys()) {
            if (IsSavedLayoutKey(key)) settings.remove(key);
        }
        for (auto it = layout.cbegin(); it != layout.cend(); ++it) settings.setValue(it.key(), it.value());
    }
    settings.sync();
}

} // namespace hl2::gui