#pragma once

#include <vector>

#include <QString>
#include <QStringList>

#include "hl2/midi/midi_command.hpp"

namespace hl2::midi {

/// Matches a known-good reference implementation's own MIDI status-byte-
/// derived event split closely enough for this app's purposes - Note
/// On/Off and Control Change are
/// the only message types any knob/fader/button/endless-encoder
/// controller in scope here actually sends.
enum class MidiMessageType {
    ControlChange,
    NoteOn,
};

/// One user-configured MIDI-to-command mapping. Persisted via QSettings,
/// see MidiMappingStore below.
struct MidiMapping {
    QString deviceName;   // RtMidi port name at mapping-creation time
    int channel = 0;      // 0-15
    MidiMessageType messageType = MidiMessageType::ControlChange;
    int ccOrNote = 0;      // CC number or note number, 0-127
    MidiCommandId command = MidiCommandId::VfoTuneStep;
    int parameter = 0;    // e.g. VFO favorite slot number - unused for most commands
    // 2026-11-27, MIDI the way Thetis does it:
    QString controlName;  // what the operator calls this control
    MidiControlType controlType = MidiControlType::Button; // only used while command is NotMapped; otherwise the command's type
    QString lightDown;    // controller-light strings (see ParseLightString): sent when the function goes on / the button is pressed,
    QString lightUp;      // when it goes off / the button is let go,
    QString lightValue;   // and with every message, carrying its value
    int thetisId = 0;     // for a NotMapped row: the Thetis command it came with, which this app has no feature for
};

/// The kind of control a row is for: the command's own, or the learned kind while it has no command.
[[nodiscard]] MidiControlType MappingControlType(const MidiMapping& mapping);

/// True when two mappings bind the same physical control (device, channel, message type, number) to the same command and
/// parameter - i.e. one of them adds nothing.
[[nodiscard]] bool SameMapping(const MidiMapping& a, const MidiMapping& b);

/// True when two mappings are for the same physical control on the same device (whatever the port number).
[[nodiscard]] bool SameControl(const MidiMapping& a, const MidiMapping& b);

/// Appends each of `added` to `existing` unless an identical mapping is already there (an import run twice used to double
/// every mapping). Returns how many were really added.
int MergeMappings(std::vector<MidiMapping>& existing, const std::vector<MidiMapping>& added);

/// QSettings persistence for the mapping list - same beginWriteArray/
/// beginReadArray shape as hl2::gui::VfoFavorites::Load/Save
/// (app/hl2_gui/vfo_favorites.cpp), just variable-length instead of a
/// fixed slot count.
class MidiMappingStore {
public:
    static std::vector<MidiMapping> Load();
    static void Save(const std::vector<MidiMapping>& mappings);
};

/// Named mapping sets (Thetis's "manage mappings"): one device's rows saved under a name, to load again later or onto
/// another device.
class MidiSetStore {
public:
    static QStringList Names();
    static void Save(const QString& name, const std::vector<MidiMapping>& rows);
    static std::vector<MidiMapping> Load(const QString& name); // the rows carry no device name
    static bool Rename(const QString& from, const QString& to); // false if `from` is missing or `to` is taken
    static void Remove(const QString& name);
};

/// The mappings after replacing everything for one device with `rows` (which are given that device's name).
[[nodiscard]] std::vector<MidiMapping> ReplaceDeviceMappings(std::vector<MidiMapping> all, const QString& deviceName,
                                                             std::vector<MidiMapping> rows);

/// The rows belonging to one device.
[[nodiscard]] std::vector<MidiMapping> MappingsForDevice(const std::vector<MidiMapping>& all, const QString& deviceName);

} // namespace hl2::midi
