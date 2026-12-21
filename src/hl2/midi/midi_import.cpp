#include "hl2/midi/midi_import.hpp"

#include <QFile>
#include <QHash>
#include <QSaveFile>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include "hl2/midi/midi_engine.hpp"
#include "hl2/midi/thetis_commands.hpp"
#include "hl2/wdsp/wdsp_channel.hpp"

namespace hl2::midi {

namespace {

using hl2::wdsp::AgcMode;
using hl2::wdsp::RxMode;

// One <Command>'s raw fields, gathered before any command-table lookup.
struct RawCommand {
    QString type;           // "CC" or "NoteOn"
    int number = -1;
    QString thetisFunction;
    QString name;
};

// A single ThetisFunction string can map to either a plain command (fixed
// parameter, usually 0) or - for the direct-select mode/AGC buttons - a
// command whose parameter is the target enum value. Band buttons are
// handled separately (resolved against liveBandNames, not this table)
// since their target isn't a fixed constant in this app.
struct FunctionMapping {
    const char* thetisFunction;
    MidiCommandId command;
    int parameter;
};

// Every ThetisFunction string this app has a real equivalent for, taken
// directly from the user's own thetis_loupedeck_ct.m2c (not guessed at -
// see that file's own <ThetisFunction> values). Anything not listed here
// and not a "Band ..." entry has no reachable feature in this app yet -
// same "map what exists, flag the rest" rule as the rest of this MIDI
// subsystem (see midi_command.hpp's own top-of-file remarks).
const std::vector<FunctionMapping>& FunctionTable() {
    static const std::vector<FunctionMapping> table = {
        {"AF Gain RX1", MidiCommandId::Rx1VolumeAdjust, 0},
        {"AF Gain Master", MidiCommandId::Rx1VolumeAdjust, 0}, // no separate master-vs-RX1 volume concept in this app
        {"AF Gain RX2", MidiCommandId::Rx2VolumeAdjust, 0},
        {"RIT Change", MidiCommandId::RitOffsetWheelAdjust, 0},
        {"Squelch RX1", MidiCommandId::SquelchThresholdAdjust, 0},
        {"Filter Width", MidiCommandId::RxFilterWidthWheelAdjust, 0},
        {"Change Freq VFO A", MidiCommandId::VfoTuneStep, 0},
        {"Change Freq VFO B", MidiCommandId::Vfo2TuneStep, 0},
        {"Drive", MidiCommandId::TxPowerAdjust, 0},
        {"Mic Gain", MidiCommandId::MicGainAdjust, 0},
        {"AGC Toggle", MidiCommandId::AgcToggle, 0},
        {"RIT On/Off", MidiCommandId::RitToggle, 0},
        {"SQL On/Off", MidiCommandId::SquelchToggle, 0},
        {"NR On/Off", MidiCommandId::NoiseReductionToggle, 0},
        {"NB On/Off", MidiCommandId::Nb1Toggle, 0}, // generic "NB" - this app's primary noise blanker (NB1)
        {"Band Up", MidiCommandId::BandStepUp, 0},
        {"Band Down", MidiCommandId::BandStepDown, 0},
        {"Mode Up", MidiCommandId::ModeStepUp, 0},
        {"Mode Down", MidiCommandId::ModeStepDown, 0},
        {"MOX", MidiCommandId::PttToggle, 0},
        {"Tune", MidiCommandId::TuneToggle, 0},
        {"Split On/Off", MidiCommandId::SplitToggle, 0},
        {"Filter Down", MidiCommandId::FilterWidthStepNarrow, 0},
        {"Filter Up", MidiCommandId::FilterWidthStepWide, 0},
        {"VFO B = VFO A", MidiCommandId::CopyVfoAtoB, 0},
        {"VFO A = VFO B", MidiCommandId::CopyVfoBtoA, 0},
        {"NB2 On/Off", MidiCommandId::Nb2Toggle, 0},
        {"SNB On/Off", MidiCommandId::SnbToggle, 0},
        {"ANF On/Off", MidiCommandId::AnfToggle, 0},
        {"VOX On/Off", MidiCommandId::VoxToggle, 0},
        {"Attenuator On/Off", MidiCommandId::StepAttenuateToggle, 0},
        {"PureSignal On/Off", MidiCommandId::PureSignalToggle, 0},
        {"Power On/Off", MidiCommandId::RadioConnectToggle, 0},
        {"Mode CWU", MidiCommandId::RxModeSelectDirect, static_cast<int>(RxMode::CwU)},
        {"Mode CWL", MidiCommandId::RxModeSelectDirect, static_cast<int>(RxMode::CwL)},
        {"Mode USB", MidiCommandId::RxModeSelectDirect, static_cast<int>(RxMode::Usb)},
        {"Mode LSB", MidiCommandId::RxModeSelectDirect, static_cast<int>(RxMode::Lsb)},
        {"Mode AM", MidiCommandId::RxModeSelectDirect, static_cast<int>(RxMode::Am)},
        {"Mode FM", MidiCommandId::RxModeSelectDirect, static_cast<int>(RxMode::Fm)},
        {"Mode DIGU", MidiCommandId::RxModeSelectDirect, static_cast<int>(RxMode::DigU)},
        {"Mode DIGL", MidiCommandId::RxModeSelectDirect, static_cast<int>(RxMode::DigL)},
        {"Mode DRM", MidiCommandId::RxModeSelectDirect, static_cast<int>(RxMode::Drm)},
        {"Mode SPEC", MidiCommandId::RxModeSelectDirect, static_cast<int>(RxMode::Spec)},
        {"Mode DSB", MidiCommandId::RxModeSelectDirect, static_cast<int>(RxMode::Dsb)},
        {"Mode SAM", MidiCommandId::RxModeSelectDirect, static_cast<int>(RxMode::Sam)},
        {"AGC Fast", MidiCommandId::AgcModeSelectDirect, static_cast<int>(AgcMode::Fast)},
        {"AGC Med", MidiCommandId::AgcModeSelectDirect, static_cast<int>(AgcMode::Medium)},
        {"AGC Slow", MidiCommandId::AgcModeSelectDirect, static_cast<int>(AgcMode::Slow)},
        {"AGC Long", MidiCommandId::AgcModeSelectDirect, static_cast<int>(AgcMode::Long)},
    };
    return table;
}

const FunctionMapping* FindFunctionMapping(const QString& thetisFunction) {
    for (const auto& entry : FunctionTable()) {
        if (thetisFunction.compare(QString::fromLatin1(entry.thetisFunction), Qt::CaseInsensitive) == 0) {
            return &entry;
        }
    }
    return nullptr;
}

// ---- Thetis's own Midi2Cat export (<ExportMidi2Cat>), 2026-10-06 -----------------------------------------------------------
// What Thetis writes from "manage Mappings > Export": one element per mapped control carrying a numeric MidiControlId and
// a numeric CatCmdId, instead of the hand-written <Command>/<ThetisFunction> format above. MidiControlId packs the raw MIDI
// message as (CC or note number << 16) | (channel << 8) | status - the "control ID includes channel / also include status" mode the
// Loupedeck CT instructions ask for (Thetis's MidiDevice builds it exactly so) - so the status byte gives the message type and
// channel, the top byte the CC or note number. CatCmdId is Thetis's own command number (thetis_commands.cpp).
// A command of this app's own that Thetis has no number for is written as CatCmdId 0 with <T1Command>/<T1Parameter>.

struct NativeRaw {
    int controlId = -1;
    int controlType = 0;
    int catCmdId = 0;
    int ownCommand = -1;
    int ownParameter = 0;
    QString name;
    QString lightDown;
    QString lightUp;
    QString lightValue;
};

constexpr int kMaxImportRows = 4096;

int BandIndexByName(const QStringList& liveBandNames, const QString& name) {
    for (int i = 0; i < liveBandNames.size(); i++) {
        if (liveBandNames[i].compare(name, Qt::CaseInsensitive) == 0) return i;
    }
    return -1;
}

MidiControlType ControlTypeFromThetis(int value, MidiControlType fallback) {
    switch (value) {
    case 1: return MidiControlType::Button;
    case 4: return MidiControlType::AbsoluteKnob;
    case 5: return MidiControlType::RelativeWheel;
    default: return fallback;
    }
}

int ControlTypeToThetis(MidiControlType type) {
    switch (type) {
    case MidiControlType::Button: return 1;
    case MidiControlType::AbsoluteKnob: return 4;
    case MidiControlType::RelativeWheel: return 5;
    }
    return 1;
}

MidiImportResult ImportNativeExport(QFile& file, const QString& deviceName, const QStringList& liveBandNames) {
    MidiImportResult result;
    QXmlStreamReader xml(&file);
    std::vector<NativeRaw> raws;
    while (!xml.atEnd() && !xml.hasError() && raws.size() < kMaxImportRows) {
        xml.readNext();
        if (!xml.isStartElement()) continue;
        if (xml.name() == QLatin1String("ExportMidi2Cat")) continue;
        if (xml.name() == QLatin1String("schema")) {
            xml.skipCurrentElement(); // the embedded XSD describes the layout; it holds no mappings
            continue;
        }
        NativeRaw raw;
        const QString elementName = xml.name().toString();
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isEndElement() && xml.name() == elementName) break;
            if (!xml.isStartElement()) continue;
            if (xml.name() == QLatin1String("MidiControlId")) raw.controlId = xml.readElementText().toInt();
            else if (xml.name() == QLatin1String("MidiControlType")) raw.controlType = xml.readElementText().toInt();
            else if (xml.name() == QLatin1String("CatCmdId")) raw.catCmdId = xml.readElementText().toInt();
            else if (xml.name() == QLatin1String("MidiControlName")) raw.name = xml.readElementText().left(200);
            else if (xml.name() == QLatin1String("MidiOutCmdDown")) raw.lightDown = xml.readElementText().left(500);
            else if (xml.name() == QLatin1String("MidiOutCmdUp")) raw.lightUp = xml.readElementText().left(500);
            else if (xml.name() == QLatin1String("MidiOutCmdSetValue")) raw.lightValue = xml.readElementText().left(500);
            else if (xml.name() == QLatin1String("T1Command")) raw.ownCommand = xml.readElementText().toInt();
            else if (xml.name() == QLatin1String("T1Parameter")) raw.ownParameter = xml.readElementText().toInt();
        }
        if (raw.controlId >= 0) raws.push_back(raw);
    }
    if (xml.hasError()) {
        result.error = QString("XML parse error: %1").arg(xml.errorString());
        return result;
    }

    QHash<QString, std::pair<int, int>> slotOwner; // slot -> (mapping index, entry index)
    for (const NativeRaw& raw : raws) {
        MidiImportEntry entry;
        entry.sourceName = raw.name.isEmpty() ? QString("Command %1").arg(raw.catCmdId) : raw.name;

        const int status = raw.controlId & 0xFF;
        const int data1 = (raw.controlId >> 16) & 0x7F;
        if (status < 0x80) {
            entry.detail = "this id has no MIDI status byte - re-export from Thetis with \"Also include status\" ticked";
            result.entries.push_back(entry);
            continue;
        }
        const int kind = status & 0xF0;
        if (kind != 0xB0 && kind != 0x90 && kind != 0x80) {
            entry.detail = QString("MIDI message type 0x%1 is not supported (only control change and note)").arg(kind, 0, 16);
            result.entries.push_back(entry);
            continue;
        }

        MidiMapping mapping;
        mapping.deviceName = deviceName;
        mapping.channel = status & 0x0F;
        mapping.messageType = kind == 0xB0 ? MidiMessageType::ControlChange : MidiMessageType::NoteOn;
        mapping.ccOrNote = data1;
        mapping.controlName = raw.name;
        mapping.lightDown = raw.lightDown;
        mapping.lightUp = raw.lightUp;
        mapping.lightValue = raw.lightValue;
        mapping.command = MidiCommandId::NotMapped;
        mapping.controlType = ControlTypeFromThetis(raw.controlType, mapping.messageType == MidiMessageType::NoteOn
                                                                         ? MidiControlType::Button
                                                                         : MidiControlType::AbsoluteKnob);

        bool works = false;
        const bool own = raw.ownCommand >= 0 && raw.ownCommand < static_cast<int>(AllMidiCommands().size());
        if (own && raw.catCmdId == 0) {
            mapping.command = static_cast<MidiCommandId>(raw.ownCommand);
            mapping.parameter = raw.ownParameter;
            works = mapping.command != MidiCommandId::NotMapped;
            entry.detail = QString("-> %1").arg(GetMidiCommandInfo(mapping.command).displayName);
        } else if (const ThetisLink* link = FindThetisLink(raw.catCmdId)) {
            const int bandIndex = link->bandName ? BandIndexByName(liveBandNames, QString::fromLatin1(link->bandName)) : 0;
            if (bandIndex < 0) {
                entry.detail = QString("no matching band in this app (%1)").arg(QString::fromLatin1(link->bandName));
                mapping.thetisId = raw.catCmdId;
            } else {
                mapping.command = link->command;
                mapping.parameter = link->bandName ? bandIndex : link->parameter;
                works = true;
                entry.detail = link->bandName ? QString("-> %1: %2").arg(QString::fromLatin1(GetMidiCommandInfo(link->command).displayName), QString::fromLatin1(link->bandName))
                                              : QString("-> %1").arg(GetMidiCommandInfo(link->command).displayName);
            }
        } else if (const ThetisCommand* known = FindThetisCommand(raw.catCmdId)) {
            entry.detail = QString("not available in this app (%1) - the row is kept").arg(known->displayName);
            mapping.thetisId = raw.catCmdId;
            mapping.controlType = known->type;
        } else if (raw.catCmdId == 0) {
            entry.detail = "no command set - the control is kept";
        } else {
            entry.detail = QString("unknown Thetis command %1, skipped").arg(raw.catCmdId);
            result.entries.push_back(entry);
            continue;
        }
        if (works) mapping.controlType = GetMidiCommandInfo(mapping.command).type;
        entry.mapped = works;

        const QString slotKey = QString("%1|%2|%3").arg(mapping.channel).arg(static_cast<int>(mapping.messageType)).arg(mapping.ccOrNote);
        const int newEntryIndex = static_cast<int>(result.entries.size());
        auto existing = slotOwner.find(slotKey);
        if (existing != slotOwner.end()) {
            result.entries[static_cast<size_t>(existing.value().second)].mapped = false;
            result.entries[static_cast<size_t>(existing.value().second)].detail = "superseded by a later mapping on the same control";
            result.mappings[static_cast<size_t>(existing.value().first)] = mapping;
            existing.value().second = newEntryIndex;
        } else {
            slotOwner.insert(slotKey, {static_cast<int>(result.mappings.size()), newEntryIndex});
            result.mappings.push_back(mapping);
        }
        result.entries.push_back(entry);
    }
    return result;
}

// An XML element name made from a device name, with the characters XML does not allow written as _xHHHH_ (as .NET does).
QString XmlElementName(const QString& deviceName) {
    QString out;
    for (int i = 0; i < deviceName.size(); i++) {
        const QChar c = deviceName[i];
        const bool letter = c.isLetter() && c.unicode() < 128;
        const bool allowed = letter || c == QLatin1Char('_') || (i > 0 && ((c.isDigit() && c.unicode() < 128) || c == '-' || c == '.'));
        if (allowed) out += c;
        else out += QString("_x%1_").arg(static_cast<int>(c.unicode()), 4, 16, QLatin1Char('0')).toUpper().replace("_X", "_x");
    }
    return out.isEmpty() ? QStringLiteral("Controller") : out;
}

int ThetisIdFor(const MidiMapping& mapping, const QStringList& liveBandNames) {
    if (mapping.command == MidiCommandId::NotMapped) return mapping.thetisId;
    const bool parameterized = GetMidiCommandInfo(mapping.command).isParameterized;
    for (const ThetisLink& link : ThetisLinks()) {
        if (link.command != mapping.command) continue;
        if (link.bandName) {
            if (mapping.parameter >= 0 && mapping.parameter < liveBandNames.size() &&
                liveBandNames[mapping.parameter].compare(QString::fromLatin1(link.bandName), Qt::CaseInsensitive) == 0) {
                return link.thetisId;
            }
        } else if (!parameterized || link.parameter == mapping.parameter) {
            return link.thetisId;
        }
    }
    return 0;
}

} // namespace

MidiImportResult ImportThetisM2cFile(const QString& filePath, const QString& deviceName,
                                      const QStringList& liveBandNames) {
    MidiImportResult result;

    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        result.error = QString("Could not open %1").arg(filePath);
        return result;
    }

    // Thetis's own export (what its "manage Mappings" writes, and what Loupedeck profile packs ship) is a different layout.
    if (file.peek(4096).contains("<ExportMidi2Cat")) return ImportNativeExport(file, deviceName, liveBandNames);

    QXmlStreamReader xml(&file);
    int channel = 0; // MidiMapping::channel is 0-15; the file's own Channel="1" is 1-based human numbering
    std::vector<RawCommand> rawCommands;

    while (!xml.atEnd() && !xml.hasError()) {
        xml.readNext();
        if (!xml.isStartElement()) continue;

        if (xml.name() == QLatin1String("Controller")) {
            bool ok = false;
            int ch = xml.attributes().value("Channel").toInt(&ok);
            if (ok && ch >= 1) channel = ch - 1;
        } else if (xml.name() == QLatin1String("Command")) {
            RawCommand raw;
            while (!(xml.isEndElement() && xml.name() == QLatin1String("Command"))) {
                xml.readNext();
                if (xml.isStartElement() && xml.name() == QLatin1String("MidiMessage")) {
                    raw.type = xml.attributes().value("Type").toString();
                    bool ok = false;
                    int num = xml.attributes().value("Number").toInt(&ok);
                    if (ok) raw.number = num;
                } else if (xml.isStartElement() && xml.name() == QLatin1String("ThetisFunction")) {
                    raw.thetisFunction = xml.readElementText();
                } else if (xml.isStartElement() && xml.name() == QLatin1String("Name")) {
                    raw.name = xml.readElementText();
                } else if (xml.atEnd()) {
                    break;
                }
            }
            rawCommands.push_back(raw);
        }
    }

    if (xml.hasError()) {
        result.error = QString("XML parse error: %1").arg(xml.errorString());
        return result;
    }

    // key -> (index into result.mappings, index into result.entries) of
    // the mapping currently occupying that (channel,type,number) slot -
    // tracked separately since result.entries gets an entry for EVERY
    // <Command> (including malformed/unmapped ones that never touch
    // result.mappings at all), so the two vectors' indices diverge as
    // soon as any unmapped entry appears before a superseded one. A later
    // <Command> on the same raw MIDI event supersedes an earlier one (the
    // file's own "CORRECTION" comment over its duplicate CC1 entry is
    // exactly this case) - MidiController's own lookup can only dispatch
    // one command per raw event, so keeping both would silently drop one
    // at runtime with no record of which; this makes that explicit in the
    // report instead.
    struct SlotOwner {
        int mappingIndex;
        int entryIndex;
    };
    QHash<QString, SlotOwner> slotOwner;

    for (const RawCommand& raw : rawCommands) {
        MidiImportEntry entry;
        entry.sourceName = raw.name.isEmpty() ? raw.thetisFunction : raw.name;

        if (raw.type.isEmpty() || raw.number < 0 || raw.thetisFunction.isEmpty()) {
            entry.detail = "malformed <Command> entry, skipped";
            result.entries.push_back(entry);
            continue;
        }

        MidiMessageType messageType =
            raw.type.compare("CC", Qt::CaseInsensitive) == 0 ? MidiMessageType::ControlChange : MidiMessageType::NoteOn;
        QString slotKey = QString("%1|%2|%3").arg(channel).arg(static_cast<int>(messageType)).arg(raw.number);

        MidiMapping mapping;
        mapping.deviceName = deviceName;
        mapping.channel = channel;
        mapping.messageType = messageType;
        mapping.ccOrNote = raw.number;

        if (raw.thetisFunction.startsWith("Band ", Qt::CaseInsensitive)) {
            QString bandName = raw.thetisFunction.mid(5).trimmed();
            int bandIndex = -1;
            for (int i = 0; i < liveBandNames.size(); i++) {
                if (liveBandNames[i].compare(bandName, Qt::CaseInsensitive) == 0) {
                    bandIndex = i;
                    break;
                }
            }
            if (bandIndex < 0) {
                entry.detail = QString("no matching band in this app (%1)").arg(bandName);
                result.entries.push_back(entry);
                continue;
            }
            mapping.command = MidiCommandId::BandSelectDirect;
            mapping.parameter = bandIndex;
            entry.mapped = true;
            entry.detail = QString("-> Band Select: %1").arg(bandName);
        } else if (const FunctionMapping* found = FindFunctionMapping(raw.thetisFunction)) {
            mapping.command = found->command;
            mapping.parameter = found->parameter;
            entry.mapped = true;
            entry.detail = QString("-> %1").arg(GetMidiCommandInfo(found->command).displayName);
        } else {
            entry.detail = QString("no app equivalent yet (%1)").arg(raw.thetisFunction);
            result.entries.push_back(entry);
            continue;
        }

        int newEntryIndex = static_cast<int>(result.entries.size());
        auto existing = slotOwner.find(slotKey);
        if (existing != slotOwner.end()) {
            SlotOwner old = existing.value();
            result.entries[static_cast<size_t>(old.entryIndex)].mapped = false;
            result.entries[static_cast<size_t>(old.entryIndex)].detail =
                QString("superseded by a later mapping on the same %1 - last definition in the file wins")
                    .arg(messageType == MidiMessageType::ControlChange ? QString("CC %1").arg(raw.number)
                                                                        : QString("Note %1").arg(raw.number));
            result.mappings[static_cast<size_t>(old.mappingIndex)] = mapping;
            slotOwner.insert(slotKey, SlotOwner{old.mappingIndex, newEntryIndex});
        } else {
            slotOwner.insert(slotKey, SlotOwner{static_cast<int>(result.mappings.size()), newEntryIndex});
            result.mappings.push_back(mapping);
        }
        result.entries.push_back(entry);
    }

    return result;
}

bool ExportThetisM2cFile(const QString& filePath, const QString& deviceName, const std::vector<MidiMapping>& rows,
                         const QStringList& liveBandNames) {
    QSaveFile file(filePath);
    if (!file.open(QIODevice::WriteOnly)) return false;
    QXmlStreamWriter xml(&file);
    xml.setAutoFormatting(true);
    xml.writeStartDocument(QStringLiteral("1.0"), true);
    xml.writeStartElement("ExportMidi2Cat");
    const QString element = XmlElementName(BaseDeviceName(deviceName));
    for (const MidiMapping& row : rows) {
        const int status = (row.messageType == MidiMessageType::ControlChange ? 0xB0 : 0x90) | (row.channel & 0x0F);
        const int controlId = ((row.ccOrNote & 0x7F) << 16) | ((row.channel & 0x0F) << 8) | status;
        const int thetisId = ThetisIdFor(row, liveBandNames);
        xml.writeStartElement(element);
        xml.writeTextElement("MidiControlId", QString::number(controlId));
        xml.writeTextElement("MidiControlName", row.controlName);
        xml.writeTextElement("MidiControlType", QString::number(ControlTypeToThetis(MappingControlType(row))));
        xml.writeTextElement("MinValue", "0");
        xml.writeTextElement("MaxValue", "127");
        xml.writeTextElement("CatCmdId", QString::number(thetisId));
        xml.writeTextElement("MidiOutCmdDown", row.lightDown);
        xml.writeTextElement("MidiOutCmdUp", row.lightUp);
        xml.writeTextElement("MidiOutCmdSetValue", row.lightValue);
        if (thetisId == 0 && row.command != MidiCommandId::NotMapped) {
            xml.writeTextElement("T1Command", QString::number(static_cast<int>(row.command)));
            xml.writeTextElement("T1Parameter", QString::number(row.parameter));
        }
        xml.writeEndElement();
    }
    xml.writeEndElement();
    xml.writeEndDocument();
    return !xml.hasError() && file.commit();
}

} // namespace hl2::midi
