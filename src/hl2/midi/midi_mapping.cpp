#include "hl2/midi/midi_mapping.hpp"

#include <QSettings>

#include <algorithm>

#include "hl2/midi/midi_engine.hpp"
#include "hl2/midi/thetis_commands.hpp"

namespace hl2::midi {

namespace {

constexpr int kMaxRows = 4096;
constexpr int kMaxSets = 256;

void WriteRows(QSettings& settings, const QString& arrayName, const std::vector<MidiMapping>& mappings) {
    settings.remove(arrayName);
    settings.beginWriteArray(arrayName);
    for (size_t i = 0; i < mappings.size(); i++) {
        settings.setArrayIndex(static_cast<int>(i));
        const MidiMapping& mapping = mappings[i];
        settings.setValue("DeviceName", mapping.deviceName);
        settings.setValue("Channel", mapping.channel);
        settings.setValue("MessageType", static_cast<int>(mapping.messageType));
        settings.setValue("CcOrNote", mapping.ccOrNote);
        settings.setValue("Command", static_cast<int>(mapping.command));
        settings.setValue("Parameter", mapping.parameter);
        settings.setValue("ControlName", mapping.controlName);
        settings.setValue("ControlType", static_cast<int>(mapping.controlType));
        settings.setValue("LightDown", mapping.lightDown);
        settings.setValue("LightUp", mapping.lightUp);
        settings.setValue("LightValue", mapping.lightValue);
        settings.setValue("ThetisId", mapping.thetisId);
    }
    settings.endArray();
}

std::vector<MidiMapping> ReadRows(QSettings& settings, const QString& arrayName) {
    std::vector<MidiMapping> result;
    // The stored size is untrusted (damaged or imported settings): bound it before reserving.
    const int count = std::clamp(settings.beginReadArray(arrayName), 0, kMaxRows);
    result.reserve(static_cast<size_t>(count));
    for (int i = 0; i < count; i++) {
        settings.setArrayIndex(i);
        MidiMapping mapping;
        mapping.deviceName = settings.value("DeviceName", "").toString();
        mapping.channel = settings.value("Channel", 0).toInt();
        mapping.messageType = static_cast<MidiMessageType>(
            settings.value("MessageType", static_cast<int>(MidiMessageType::ControlChange)).toInt());
        mapping.ccOrNote = settings.value("CcOrNote", 0).toInt();
        // Bounds-checked, 2026-08-29 (audit finding): an out-of-range command number makes GetMidiCommandInfo throw inside a
        // message handler. A bad row is dropped rather than bound to a command the operator never chose. The ids are a
        // contiguous 0-based range in AllMidiCommands()'s own order, so a range check is enough.
        const int rawCommand = settings.value("Command", static_cast<int>(MidiCommandId::VfoTuneStep)).toInt();
        if (rawCommand < 0 || rawCommand >= static_cast<int>(AllMidiCommands().size())) continue;
        mapping.command = static_cast<MidiCommandId>(rawCommand);
        mapping.parameter = settings.value("Parameter", 0).toInt();
        mapping.controlName = settings.value("ControlName").toString();
        const int rawType = settings.value("ControlType", static_cast<int>(GetMidiCommandInfo(mapping.command).type)).toInt();
        mapping.controlType = static_cast<MidiControlType>(std::clamp(rawType, 0, 2));
        mapping.lightDown = settings.value("LightDown").toString();
        mapping.lightUp = settings.value("LightUp").toString();
        mapping.lightValue = settings.value("LightValue").toString();
        mapping.thetisId = settings.value("ThetisId", 0).toInt();
        // Rows imported before T1 had these (2026-12-02) were kept as "no function": they now get it, without importing again.
        // Only these numbers: none of them could be given anything else on import, so nothing the operator chose is replaced.
        if (mapping.command == MidiCommandId::NotMapped && (mapping.thetisId == 15 || mapping.thetisId == 306 || mapping.thetisId == 307)) {
            if (const ThetisLink* link = FindThetisLink(mapping.thetisId)) {
                mapping.command = link->command;
                mapping.parameter = link->parameter;
            }
        }
        result.push_back(mapping);
    }
    settings.endArray();
    return result;
}

// A set name may hold any character; '/' and '\' mean a sub-group to QSettings.
QString SetKey(const QString& name) {
    return QString::fromLatin1(name.toUtf8().toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
}

} // namespace

MidiControlType MappingControlType(const MidiMapping& mapping) {
    return mapping.command == MidiCommandId::NotMapped ? mapping.controlType : GetMidiCommandInfo(mapping.command).type;
}

bool SameMapping(const MidiMapping& a, const MidiMapping& b) {
    return a.deviceName == b.deviceName && a.channel == b.channel && a.messageType == b.messageType && a.ccOrNote == b.ccOrNote &&
           a.command == b.command && a.parameter == b.parameter;
}

bool SameControl(const MidiMapping& a, const MidiMapping& b) {
    return BaseDeviceName(a.deviceName) == BaseDeviceName(b.deviceName) && a.channel == b.channel &&
           a.messageType == b.messageType && a.ccOrNote == b.ccOrNote;
}

int MergeMappings(std::vector<MidiMapping>& existing, const std::vector<MidiMapping>& added) {
    int count = 0;
    for (const MidiMapping& mapping : added) {
        const bool known = std::any_of(existing.begin(), existing.end(), [&](const MidiMapping& have) { return SameMapping(have, mapping); });
        if (known) continue;
        existing.push_back(mapping);
        ++count;
    }
    return count;
}

std::vector<MidiMapping> MidiMappingStore::Load() {
    QSettings settings;
    std::vector<MidiMapping> rows = ReadRows(settings, "MidiMappings");
    // Earlier versions had one controller and ignored this name, so a row saved without one belongs to that controller.
    const QString onlyDevice = settings.value("midi/lastDeviceName").toString();
    for (MidiMapping& row : rows) {
        if (row.deviceName.isEmpty()) row.deviceName = onlyDevice;
    }
    return rows;
}

void MidiMappingStore::Save(const std::vector<MidiMapping>& mappings) {
    QSettings settings;
    WriteRows(settings, "MidiMappings", mappings);
}

QStringList MidiSetStore::Names() {
    QSettings settings;
    settings.beginGroup("MidiSets");
    QStringList names;
    const QStringList keys = settings.childGroups();
    for (const QString& key : keys) {
        const QString name = settings.value(key + "/Name").toString();
        if (!name.isEmpty()) names << name;
        if (names.size() >= kMaxSets) break;
    }
    settings.endGroup();
    names.sort(Qt::CaseInsensitive);
    return names;
}

void MidiSetStore::Save(const QString& name, const std::vector<MidiMapping>& rows) {
    if (name.trimmed().isEmpty()) return;
    std::vector<MidiMapping> stored = rows;
    for (MidiMapping& row : stored) row.deviceName.clear();
    QSettings settings;
    settings.beginGroup("MidiSets/" + SetKey(name.trimmed()));
    settings.setValue("Name", name.trimmed());
    WriteRows(settings, "Rows", stored);
    settings.endGroup();
}

std::vector<MidiMapping> MidiSetStore::Load(const QString& name) {
    QSettings settings;
    settings.beginGroup("MidiSets/" + SetKey(name.trimmed()));
    std::vector<MidiMapping> rows = ReadRows(settings, "Rows");
    settings.endGroup();
    return rows;
}

bool MidiSetStore::Rename(const QString& from, const QString& to) {
    const QString target = to.trimmed();
    const QStringList names = Names();
    if (target.isEmpty() || !names.contains(from) || names.contains(target)) return false;
    Save(target, Load(from));
    Remove(from);
    return true;
}

void MidiSetStore::Remove(const QString& name) {
    if (name.trimmed().isEmpty()) return;
    QSettings settings;
    settings.remove("MidiSets/" + SetKey(name.trimmed()));
}

std::vector<MidiMapping> ReplaceDeviceMappings(std::vector<MidiMapping> all, const QString& deviceName,
                                               std::vector<MidiMapping> rows) {
    const QString base = BaseDeviceName(deviceName);
    std::erase_if(all, [&](const MidiMapping& m) { return BaseDeviceName(m.deviceName) == base; });
    for (MidiMapping& row : rows) {
        row.deviceName = deviceName;
        all.push_back(std::move(row));
    }
    return all;
}

std::vector<MidiMapping> MappingsForDevice(const std::vector<MidiMapping>& all, const QString& deviceName) {
    const QString base = BaseDeviceName(deviceName);
    std::vector<MidiMapping> rows;
    for (const MidiMapping& m : all) {
        if (BaseDeviceName(m.deviceName) == base) rows.push_back(m);
    }
    return rows;
}

} // namespace hl2::midi
