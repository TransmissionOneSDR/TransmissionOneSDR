#include "hl2/midi/midi_engine.hpp"

#include <algorithm>

#include <QRegularExpression>
#include <QStringList>

namespace hl2::midi {

namespace {

bool IsStarlight(const QString& name) { return name.contains("djcontrol", Qt::CaseInsensitive) && name.contains("starlight", Qt::CaseInsensitive); }
bool IsDj2Go2Touch(const QString& name) {
    return name.contains("dj2go2", Qt::CaseInsensitive) && name.contains("touch", Qt::CaseInsensitive);
}
bool IsCmd(const QString& name) { return name.contains("cmd", Qt::CaseInsensitive); }
bool IsPl1(const QString& name) { return IsCmd(name) && name.contains("pl-1", Qt::CaseInsensitive); }
bool IsCmdMicro(const QString& name) { return IsCmd(name) && name.contains("micro", Qt::CaseInsensitive); }

} // namespace

std::optional<MidiIncoming> DecodeMessage(const QString& deviceName, int status, int data1, int data2) {
    const int kind = (status >> 4) & 0x0F;
    MidiIncoming in;
    in.status = status & 0xFF;
    in.channel = status & 0x0F;
    in.number = data1 & 0x7F;
    in.value = data2 & 0x7F;

    if (kind == 0xB) {
        // Controller numbers 120-127 are not controls: MIDI 1.0 keeps them for Channel Mode messages (All Sound Off, All
        // Notes Off and so on), which a device or driver can send by itself. They must never press anything.
        if (in.number >= kFirstChannelModeNumber) return std::nullopt;
        in.type = MidiMessageType::ControlChange;
    } else if (kind == 0x9) {
        in.type = MidiMessageType::NoteOn;
    } else if (kind == 0x8) {
        in.type = MidiMessageType::NoteOn;
        in.value = 0;
    } else if (kind == 0xE && IsPl1(deviceName) && in.channel == 0) {
        in.type = MidiMessageType::ControlChange; // the PL-1's slider sends pitch bend; Thetis calls it control 73
        in.number = 73;
        return in;
    } else {
        return std::nullopt;
    }

    // The channels below are counted from 1, as the makers number them.
    const int channel1 = in.channel + 1;
    if (IsStarlight(deviceName)) {
        // Touching a jog wheel, and a second copy of the vinyl button.
        if (in.number == 0x08 && (in.status == 0x91 || in.status == 0x92) && (channel1 == 2 || channel1 == 3)) return std::nullopt;
        if (in.number == 0x03 && in.status == 0x91) return std::nullopt;
    }
    if (IsDj2Go2Touch(deviceName) && in.number == 0x09 && (in.status == 0xB0 || in.status == 0xB1)) in.value = 127 - in.value;

    // Behringer CMD Micro: Thetis gives these controls its own numbers, so mapping files from Thetis expect them.
    if (IsCmdMicro(deviceName) && in.status == 0xB0) {
        static constexpr std::pair<int, int> kRemap[] = {{0x10, 73}, {0x12, 74}, {0x22, 75}, {0x20, 76},
                                                        {0x11, 77}, {0x21, 78}, {0x30, 79}, {0x31, 80}};
        for (const auto& [from, to] : kRemap) {
            if (in.number == from) {
                in.number = to;
                break;
            }
        }
    }
    return in;
}

int WheelDirection(int value) {
    if (value >= 1 && value <= 32) return 1;
    if (value >= 33 && value <= 63) return -1;
    if (value >= 65 && value <= 95) return 1;
    if (value >= 96 && value <= 127) return -1;
    return 0; // 0 and 64 are no movement
}

int VfoWheelMultiplier(const QString& deviceName, int value) {
    if (!IsCmd(deviceName)) return 1;
    // A CMD wheel sends values further from 64 the faster it is turned.
    const int distance = value > 64 ? value - 64 : 64 - value;
    if (IsPl1(deviceName)) {
        if (distance >= 12 && distance <= 54) return 200;
        if (distance >= 8 && distance <= 11) return 11;
        if (distance == 7) return 7;
        if (distance == 6) return 3;
        return 1;
    }
    if (distance >= 6 && distance <= 54) return 200;
    if (distance >= 4 && distance <= 5) return 11;
    if (distance == 3) return 7;
    if (distance == 2) return 3;
    return 1;
}

QString BaseDeviceName(const QString& portName) {
    static const QRegularExpression trailingNumber(QStringLiteral("\\s+\\d+$"));
    QString name = portName;
    name.remove(trailingNumber);
    return name.trimmed();
}

std::vector<MidiOutMessage> ParseLightString(const QString& text, const MidiIncoming& incoming, int value, bool* ok) {
    static const QRegularExpression separators(QStringLiteral("[\\s,;:]+"));
    std::vector<MidiOutMessage> result;
    bool allValid = true;
    for (const QString& rawGroup : text.split(separators, Qt::SkipEmptyParts)) {
        const QString group = rawGroup.toUpper();
        if (group.size() != 6) {
            allValid = false;
            continue;
        }
        bool statusOk = false;
        bool controlOk = false;
        bool valueOk = false;
        QString statusText = group.mid(0, 2);
        const QString controlText = group.mid(2, 2);
        const QString valueText = group.mid(4, 2);
        int status = 0;
        if (statusText == "SS") {
            status = incoming.status;
            statusOk = true;
        } else {
            statusText.replace(QLatin1Char('X'), QString::number(incoming.channel, 16).toUpper());
            status = statusText.toInt(&statusOk, 16);
        }
        int control = incoming.number;
        controlOk = true;
        if (controlText != "YY") control = controlText.toInt(&controlOk, 16);
        int data = std::clamp(value, 0, 127);
        valueOk = true;
        if (valueText != "VV") data = valueText.toInt(&valueOk, 16);
        // Only channel messages: a mapping file must not be able to send system messages to a device.
        if (!statusOk || !controlOk || !valueOk || status < 0x80 || status > 0xEF || control < 0 || control > 127 || data < 0 ||
            data > 127) {
            allValid = false;
            continue;
        }
        result.push_back(MidiOutMessage{{static_cast<unsigned char>(status), static_cast<unsigned char>(control),
                                         static_cast<unsigned char>(data)}});
        if (result.size() >= 64) break;
    }
    if (ok) *ok = allValid;
    return result;
}

MidiControlType GuessControlType(MidiMessageType type, const std::vector<int>& values) {
    if (type == MidiMessageType::NoteOn || values.empty()) return MidiControlType::Button;
    const bool onlyEnds = std::all_of(values.begin(), values.end(), [](int v) { return v == 0 || v == 127; });
    // A button sends 127 then 0 (or just one of them). A wheel turned one way repeats the same value many times.
    if (onlyEnds && values.size() <= 2) return MidiControlType::Button;
    const bool wheelValues = std::all_of(values.begin(), values.end(), [](int v) {
        return (v >= 1 && v <= 3) || (v >= 61 && v <= 67 && v != 64) || v >= 125;
    });
    if (wheelValues) return MidiControlType::RelativeWheel;
    return MidiControlType::AbsoluteKnob;
}

} // namespace hl2::midi
