#pragma once

#include <QCheckBox>
#include <QSettings>
#include <QString>
#include <QStringList>
#include <QWidget>

#include <algorithm>
#include <span>

// TX audio profile save/load, 2026-08-24 - lets the user snapshot the TX
// audio-character knobs that matter (ALC, Leveler, Mic Gain) under a
// name and restore them later - e.g. saving a known-good baseline
// before experimenting. (Originally also used by the "Auto-Tune TX"
// optimizer to save its own result; that feature was removed 2026-08-27
// as non-functional - this profile store itself is unaffected and still
// fully wired to Settings > Transmit > TX's own Save As/Load/Delete buttons.)
//
// Deliberately reuses the SAME widgets/registry keys the rest of the app
// already live-binds via PersistSpin/PersistDoubleSpin/PersistCheck
// (settings_persist.hpp) - a "profile" is just a named snapshot of a few
// of those same keys under their own txProfiles/<name>/ group, not a
// second, parallel settings tree. Loading a profile is therefore just
// `widget->setProperty("value"/"checked", loadedValue)` on each already-
// existing widget - Qt's own property system correctly re-fires the
// widget's real valueChanged/toggled signal, which cascades through
// BOTH the widget's original OnXChanged handler (pushes to WDSP/
// hardware, exactly as if the user had dragged the control themselves)
// AND its own PersistSpin/PersistCheck save-back lambda (keeps the
// normal top-level "tx/..." key in sync with whatever was just loaded)
// - no new runtime-push plumbing needed at all.
namespace hl2::gui {

// One entry: the live widget, its Qt property name ("value" for
// QSpinBox/QDoubleSpinBox, "checked" for QCheckBox), and the SHORT name
// used inside a profile group (kept separate from the widget's own
// top-level "tx/..." PersistSpin key so a profile group's contents read
// cleanly on their own, e.g. txProfiles/MyProfile/alcMaxGainDb).
struct TxProfileEntry {
    QWidget* widget;
    const char* property;
    QString shortKey;
};

inline QStringList ListTxProfiles() {
    QSettings settings;
    settings.beginGroup("txProfiles");
    QStringList names = settings.childGroups();
    settings.endGroup();
    names.sort(Qt::CaseInsensitive);
    return names;
}

inline void SaveTxProfile(const QString& name, const QList<TxProfileEntry>& entries) {
    QSettings settings;
    settings.beginGroup("txProfiles/" + name);
    for (const auto& entry : entries) {
        settings.setValue(entry.shortKey, entry.widget->property(entry.property));
    }
    settings.endGroup();
}

// Pushes every saved value back onto its live widget - see this header's
// own top remarks for why that alone is enough to both restore the
// setting AND push it to hardware, with no separate apply step.
inline void LoadTxProfile(const QString& name, const QList<TxProfileEntry>& entries) {
    QSettings settings;
    settings.beginGroup("txProfiles/" + name);
    for (const auto& entry : entries) {
        if (settings.contains(entry.shortKey)) {
            entry.widget->setProperty(entry.property, settings.value(entry.shortKey));
        }
    }
    settings.endGroup();
}

/// Quick tone's three groups of transmit equaliser bands: 0 bass (below 400 Hz), 1 middle (to 2 kHz), 2 treble.
inline int TxToneGroup(double frequencyHz) { return frequencyHz < 400.0 ? 0 : (frequencyHz <= 2000.0 ? 1 : 2); }

/// Moves one group's bands in a stored profile by `deltaDb`, within the limits, and switches its equaliser on. A profile that does not
/// exist is not created.
inline bool NudgeStoredTxTone(const QString& name, int group, double deltaDb, std::span<const double> bandFrequenciesHz, double lowestDb, double highestDb) {
    if (!ListTxProfiles().contains(name)) return false;
    QSettings settings;
    settings.beginGroup("txProfiles/" + name);
    for (size_t i = 0; i < bandFrequenciesHz.size(); ++i) {
        const QString key = QString("eqBand%1").arg(i);
        if (TxToneGroup(bandFrequenciesHz[i]) != group || !settings.contains(key)) continue;
        settings.setValue(key, std::clamp(settings.value(key).toDouble() + deltaDb, lowestDb, highestDb));
    }
    settings.setValue("eqEnabled", true);
    return true;
}

inline void DeleteTxProfile(const QString& name) { QSettings().remove("txProfiles/" + name); }

} // namespace hl2::gui
