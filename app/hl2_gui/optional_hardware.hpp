#pragma once

#include <QString>

// Optional accessory hardware (2026-10-09): not everyone has an amplifier, an antenna switch, an antenna tuner or a rotator, so the installer offers
// each as an optional component and the program shows and contacts them only when they are wanted.
//
// Whether a device is wanted is decided, in order, by:
//   1. the operator's own choice in Settings > External Devices > Optional hardware (saved as hardware/<name>);
//   2. an earlier setup that already used the device (a saved port, address or shown panel), so an upgrade never hides hardware in use;
//   3. the installer: a component the operator ticked leaves a marker file <install dir>\optional\<name>.flag next to the program;
//   4. a build with no installer marker at all (a development build or a plain unzip) shows everything.
namespace hl2::gui {

enum class OptionalDevice { Amplifier, AntennaSwitch, AntennaTuner, Rotator };

/// True when the device's controls should be shown and its connection offered.
[[nodiscard]] bool OptionalDeviceEnabled(OptionalDevice device);

/// The Loupedeck CT (2026-12-02): when the installer's question is answered No, nothing about it is installed or shown. Only the
/// installer decides: true when it left bin/optional/loupedeck.flag, and in a build with no installer marker at all.
[[nodiscard]] bool LoupedeckInstalled();

/// Saves the operator's choice (rule 1 above).
void SetOptionalDeviceEnabled(OptionalDevice device, bool enabled);

/// Tests only: reads the installer marker files from this folder instead of the one next to the program (empty = the normal one),
/// so tests running side by side do not share and delete each other's marker files.
void SetOptionalMarkerDirForTesting(const QString& dir);

/// The short name used in settings keys and marker file names: "amplifier", "antennaSwitch", "antennaTuner", "rotator".
[[nodiscard]] QString OptionalDeviceKey(OptionalDevice device);

} // namespace hl2::gui
