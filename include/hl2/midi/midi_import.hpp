#pragma once

#include <QString>
#include <QStringList>
#include <vector>

#include "hl2/midi/midi_mapping.hpp"

// .m2c mapping file import, 2026-08-28 (user: "this is my file can this be
// imported thetis_loupedeck_ct.m2c" - a real, existing Midi2Cat mapping
// file for their Loupedeck CT, from a well-known reference
// implementation's Midi2Cat feature). NOTE: the .m2c schema this reads
// is a plain user-authored XML format (<MidiControllerDefinitions>/
// <Controller>/<Command><MidiMessage/><ThetisFunction/><InputType/>
// <Name/></Command>), NOT that reference implementation's own internal
// Midi2Cat serialization - confirmed by reading the user's actual file,
// not guessed. The `<ThetisFunction>` tag name itself is kept exactly as
// the real file format uses it (this parser reads real files, so its tag
// names must match theirs, not be reworded for their own sake). See this
// file's own .cpp for the full ThetisFunction-name -> MidiCommandId
// lookup table and its own remarks on what's mappable vs. backlog.
namespace hl2::midi {

/// One entry from the source file, always present in the report
/// regardless of whether it produced a usable mapping - lets the Import UI
/// show a full audit (what mapped, what didn't, and why).
struct MidiImportEntry {
    QString sourceName;  // the file's own <Name> for this command
    bool mapped = false;
    QString detail;      // e.g. "-> Band Up" or "no app equivalent for RF Gain yet"
};

struct MidiImportResult {
    std::vector<MidiMapping> mappings;
    std::vector<MidiImportEntry> entries; // one per <Command> in the file, in file order
    QString error; // non-empty only if the file itself couldn't be opened/parsed at all
};

/// Imports one .m2c file. `deviceName` is stamped onto every produced
/// MidiMapping (the device currently selected in the Settings > External
/// Devices > MIDI section - matches its own manual Add-Mapping convention,
/// since the
/// file itself doesn't know which real RtMidi port name this app will see
/// the controller as). `liveBandNames` is this app's actual live
/// _bandCombo text list (kBands has 11 entries, NOT the file's 12 band
/// buttons - "Band 6m"/"Band 2m" don't exist here) - used to resolve a
/// "Band 40m" entry to the correct BandSelectDirect parameter by NAME
/// rather than assuming index order matches the file.
MidiImportResult ImportThetisM2cFile(const QString& filePath, const QString& deviceName,
                                      const QStringList& liveBandNames);

/// Writes one device's rows in the layout Thetis exports, 2026-11-27. Commands of this app's own that Thetis has no number
/// for are carried in two extra fields, which only this app reads. False if the file could not be written.
bool ExportThetisM2cFile(const QString& filePath, const QString& deviceName, const std::vector<MidiMapping>& rows,
                         const QStringList& liveBandNames);

} // namespace hl2::midi
