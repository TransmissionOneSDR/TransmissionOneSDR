#pragma once

#include <QSettings>
#include <QString>
#include <QStringList>

// The installer's "set up a Loupedeck CT" choice (2026-11-30, user: "add everything that is required so it automatically
// installs ready to use"). The installer only leaves a request; the program carries it out at its next start, as the signed-in
// user: T1's MIDI actions for the CT, the TCI server the dial screens connect to, and the paths of the dial plugin and the CT
// profile, which are then opened so the Loupedeck software installs them itself.
namespace hl2::gui {

/// The CT's MIDI port name, as the shipped mapping was made for it (Windows adds numbers, which T1 ignores).
inline constexpr const char* kLoupedeckCtMidiDevice = "Loupedeck CT";

struct LoupedeckSetupPlan {
    bool softwareFound = false;     // false: the Loupedeck software is not installed, and nothing was changed
    int midiAdded = 0;              // MIDI actions added for the CT
    bool midiKept = false;          // the CT already had MIDI actions: they were left exactly as they were
    QString pluginPackage;          // to open so Loupedeck installs it; empty = already there or not shipped
    QString profilePackage;         // to open so Loupedeck imports it; empty = not shipped
    QStringList problems;           // plain words, for the person
};

/// `assets` is the folder shipped with the program (T1Dial.lplug4, t1-ct-midi.m2c, t1-ct-profile.lp5); `logiFolder` is the
/// Loupedeck software's folder for this user. MIDI actions go into the program's own settings (the default QSettings), the rest
/// into `settings`. `bandNames` are T1's band names, in the order of its band list.
[[nodiscard]] LoupedeckSetupPlan PrepareLoupedeckSetup(const QString& assets, const QString& logiFolder, QSettings& settings,
                                                       const QStringList& bandNames);

/// What to tell the person once the program is up.
[[nodiscard]] QString LoupedeckSetupMessage(const LoupedeckSetupPlan& plan);

} // namespace hl2::gui
