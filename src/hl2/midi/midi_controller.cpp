#include "hl2/midi/midi_controller.hpp"

#include <rtmidi/RtMidi.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include <QMetaObject>
#include <QSettings>

namespace hl2::midi {

namespace {
constexpr const char* kChosenKey = "midi/enabledDevices";
constexpr const char* kOldDeviceKey = "midi/lastDeviceName"; // the single device of earlier versions
constexpr const char* kPerStepKey = "midi/messagesPerTuneStep";
constexpr int kMaxPerStep = 50;
constexpr int kLowSensitivity = 4; // what "VFO wheel sensitivity high/low" switches to
} // namespace

struct MidiController::Port {
    MidiController* owner = nullptr;
    QString name;
    std::unique_ptr<RtMidiIn> in;
    std::unique_ptr<RtMidiOut> out; // null if the device has no output (then it has no lights to write)
};

MidiController::MidiController(QObject* parent) : QObject(parent) {
    _messagesPerStep = std::clamp(QSettings().value(kPerStepKey, 1).toInt(), 1, kMaxPerStep);
}

MidiController::~MidiController() {
    blockSignals(true); // at shutdown the windows that listen may be half gone
    CloseAll();
}

std::vector<QString> MidiController::AvailablePorts() {
    std::vector<QString> ports;
    try {
        RtMidiIn probe;
        const unsigned int count = probe.getPortCount();
        ports.reserve(count);
        for (unsigned int i = 0; i < count; i++) ports.push_back(QString::fromStdString(probe.getPortName(i)));
    } catch (const RtMidiError&) {
        // No MIDI system available: no ports.
    }
    return ports;
}

MidiController::Port* MidiController::FindPort(const QString& portName) const {
    const QString base = BaseDeviceName(portName);
    for (const auto& port : _ports) {
        if (port->name == portName) return port.get();
    }
    for (const auto& port : _ports) {
        if (BaseDeviceName(port->name) == base) return port.get();
    }
    return nullptr;
}

bool MidiController::IsOpen(const QString& portName) const {
    return FindPort(portName) != nullptr;
}

QStringList MidiController::OpenDevices() const {
    QStringList names;
    for (const auto& port : _ports) names << port->name;
    return names;
}

bool MidiController::Open(const QString& portName) {
    if (IsOpen(portName)) return true;
    const std::vector<QString> available = AvailablePorts();
    // The exact name first; failing that, the same device under another port number.
    int index = -1;
    for (size_t i = 0; i < available.size() && index < 0; i++) {
        if (available[i] == portName) index = static_cast<int>(i);
    }
    for (size_t i = 0; i < available.size() && index < 0; i++) {
        if (BaseDeviceName(available[i]) == BaseDeviceName(portName)) index = static_cast<int>(i);
    }
    if (index < 0) return false;

    auto port = std::make_unique<Port>();
    port->owner = this;
    port->name = available[static_cast<size_t>(index)];
    try {
        port->in = std::make_unique<RtMidiIn>();
        port->in->ignoreTypes(true, true, true); // system exclusive, timing and sensing are never controls
        port->in->setCallback(&MidiController::RtMidiCallback, port.get());
        port->in->openPort(static_cast<unsigned int>(index));
    } catch (const RtMidiError&) {
        return false; // in use by another program, or unplugged since it was listed
    }
    try {
        auto out = std::make_unique<RtMidiOut>();
        const unsigned int count = out->getPortCount();
        for (unsigned int i = 0; i < count; i++) {
            if (BaseDeviceName(QString::fromStdString(out->getPortName(i))) == BaseDeviceName(port->name)) {
                out->openPort(i);
                port->out = std::move(out);
                break;
            }
        }
    } catch (const RtMidiError&) {
        port->out.reset(); // controls still work, only the lights do not
    }
    _ports.push_back(std::move(port));
    emit devicesChanged();
    return true;
}

void MidiController::Close(const QString& portName) {
    Port* found = FindPort(portName);
    if (!found) return;
    try {
        found->in->cancelCallback();
        found->in->closePort();
        if (found->out) found->out->closePort();
    } catch (const RtMidiError&) {
        // Unplugged while open: nothing left to close.
    }
    std::erase_if(_ports, [found](const std::unique_ptr<Port>& port) { return port.get() == found; });
    emit devicesChanged();
}

void MidiController::CloseAll() {
    while (!_ports.empty()) Close(_ports.back()->name);
}

QStringList MidiController::ChosenDevices() {
    QSettings settings;
    if (settings.contains(kChosenKey)) return settings.value(kChosenKey).toStringList();
    const QString previous = settings.value(kOldDeviceKey).toString();
    return previous.isEmpty() ? QStringList() : QStringList{previous};
}

void MidiController::SetDeviceChosen(const QString& portName, bool chosen) {
    QStringList devices = ChosenDevices();
    const QString base = BaseDeviceName(portName);
    devices.removeIf([&](const QString& name) { return BaseDeviceName(name) == base; });
    if (chosen) devices << portName;
    QSettings().setValue(kChosenKey, devices);
    if (chosen) {
        Open(portName);
    } else {
        Close(portName);
    }
    emit devicesChanged();
}

void MidiController::OpenChosenDevices() {
    for (const QString& name : ChosenDevices()) Open(name);
}

void MidiController::SetMappings(std::vector<MidiMapping> mappings) {
    _mappings = std::move(mappings);
    _wheelCounts.clear();
    RebuildLookup();
}

void MidiController::RebuildLookup() {
    _lookup.clear();
    for (size_t i = 0; i < _mappings.size(); i++) {
        const MidiMapping& m = _mappings[i];
        _lookup[{BaseDeviceName(m.deviceName), m.channel, static_cast<int>(m.messageType), m.ccOrNote}] = i;
    }
}

void MidiController::SetWheelMessagesPerStep(int count) {
    const int bounded = std::clamp(count, 1, kMaxPerStep);
    if (bounded == _messagesPerStep) return;
    _messagesPerStep = bounded;
    _wheelCounts.clear();
    QSettings().setValue(kPerStepKey, bounded);
    emit messagesPerStepChanged(bounded);
}

void MidiController::RtMidiCallback(double /*timeStamp*/, std::vector<unsigned char>* message, void* userData) {
    // Fires on RtMidi's own backend thread, never the Qt GUI thread: it must not touch a widget or this object's state. The
    // only safe thing is to hand the bytes to the GUI thread with a queued call. The port outlives its callback (Close
    // cancels the callback first), and the name is copied so the queued call does not need the port.
    if (!message || message->empty()) return;
    const auto* port = static_cast<const Port*>(userData);
    if (!port || !port->owner) return;
    MidiController* owner = port->owner;
    const QString name = port->name;
    const int status = message->at(0);
    const int data1 = message->size() > 1 ? message->at(1) : 0;
    const int data2 = message->size() > 2 ? message->at(2) : 0;
    QMetaObject::invokeMethod(
        owner, [owner, name, status, data1, data2] { owner->ProcessMessage(name, status, data1, data2); }, Qt::QueuedConnection);
}

void MidiController::SendLights(const QString& deviceName, const QString& lightString, const MidiIncoming& incoming, int value) {
    if (lightString.trimmed().isEmpty()) return;
    Port* port = FindPort(deviceName);
    for (const MidiOutMessage& message : ParseLightString(lightString, incoming, value)) {
        if (port && port->out) {
            try {
                port->out->sendMessage(message.bytes.data(), message.Length());
            } catch (const RtMidiError&) {
                // Unplugged: the lights are not worth an error.
            }
        }
        emit lightSent(deviceName, QByteArray(reinterpret_cast<const char*>(message.bytes.data()),
                                              static_cast<qsizetype>(message.Length())));
    }
}

void MidiController::SendButtonLights(const QString& deviceName, const MidiMapping& mapping, const MidiIncoming& incoming) {
    const bool pressed = incoming.value > 0;
    const std::optional<bool> state = _stateQuery ? _stateQuery(mapping.command, mapping.parameter) : std::nullopt;
    if (state) {
        // An on/off function: the light shows whether it is now on, and letting go of the button changes nothing.
        if (pressed) SendLights(deviceName, *state ? mapping.lightDown : mapping.lightUp, incoming, incoming.value);
        return;
    }
    SendLights(deviceName, pressed ? mapping.lightDown : mapping.lightUp, incoming, incoming.value);
}

bool MidiController::RunOwnCommand(MidiCommandId command) {
    switch (command) {
    case MidiCommandId::WheelStepsUp: SetWheelMessagesPerStep(_messagesPerStep + 1); return true;
    case MidiCommandId::WheelStepsDown: SetWheelMessagesPerStep(_messagesPerStep - 1); return true;
    case MidiCommandId::WheelStepsToggle: SetWheelMessagesPerStep(_messagesPerStep == 1 ? kLowSensitivity : 1); return true;
    case MidiCommandId::WheelSwapVfo: _swapVfoWheels = !_swapVfoWheels; return true;
    default: return false;
    }
}

void MidiController::ProcessMessage(const QString& deviceName, int status, int data1, int data2) {
    const std::optional<MidiIncoming> decoded = DecodeMessage(deviceName, status, data1, data2);
    if (!decoded) return;
    const MidiIncoming in = *decoded;

    if (_learning) {
        emit messageSeen(deviceName, in.status, in.number, in.value, QStringLiteral("learning - nothing done"));
        emit messageLearned(deviceName, in.channel, in.type, in.number, in.value);
        return;
    }

    const auto found = _lookup.find({BaseDeviceName(deviceName), in.channel, static_cast<int>(in.type), in.number});
    if (found == _lookup.end()) {
        emit messageSeen(deviceName, in.status, in.number, in.value, QStringLiteral("no mapping"));
        return;
    }
    const MidiMapping mapping = _mappings[found->second]; // a copy: a command may change the table while it runs
    if (mapping.command == MidiCommandId::NotMapped) {
        emit messageSeen(deviceName, in.status, in.number, in.value,
                         mapping.thetisId > 0 ? QStringLiteral("command not available in this app") : QStringLiteral("no command set"));
        return;
    }
    const MidiCommandInfo& info = GetMidiCommandInfo(mapping.command);
    const QString label = QString::fromLatin1(info.displayName);

    switch (info.type) {
    case MidiControlType::Button:
        if (in.value > 0) {
            emit messageSeen(deviceName, in.status, in.number, in.value, label);
            if (!RunOwnCommand(mapping.command)) emit commandTriggered(mapping.command, mapping.parameter, 1.0);
        } else {
            emit messageSeen(deviceName, in.status, in.number, in.value, label + QStringLiteral(" - released"));
        }
        SendButtonLights(deviceName, mapping, in);
        break;
    case MidiControlType::AbsoluteKnob: {
        const double fraction = std::clamp(in.value, 0, 127) / 127.0;
        const double value = info.rangeMin + fraction * (info.rangeMax - info.rangeMin);
        emit messageSeen(deviceName, in.status, in.number, in.value, label);
        emit commandTriggered(mapping.command, mapping.parameter, value);
        break;
    }
    case MidiControlType::RelativeWheel: {
        const int direction = WheelDirection(in.value);
        if (direction == 0) return;
        MidiCommandId command = mapping.command;
        int steps = direction;
        if (command == MidiCommandId::VfoTuneStep || command == MidiCommandId::Vfo2TuneStep) {
            // Thetis: a tuning step is taken every N messages in the same direction; turning back starts the count again.
            auto& [lastDirection, count] = _wheelCounts[{BaseDeviceName(deviceName), in.channel, in.number}];
            count = direction == lastDirection ? count + 1 : 1;
            lastDirection = direction;
            if (count < _messagesPerStep) return;
            count = 0;
            steps = direction * VfoWheelMultiplier(deviceName, in.value);
            if (_swapVfoWheels) {
                command = command == MidiCommandId::VfoTuneStep ? MidiCommandId::Vfo2TuneStep : MidiCommandId::VfoTuneStep;
            }
        } else if ((command == MidiCommandId::Rx1VolumeWheel || command == MidiCommandId::Rx2VolumeWheel) && in.value >= 33 &&
                   in.value <= 95) {
            // Thetis moves the volume by the distance from 64, so a faster turn moves it further.
            steps = in.value - 64;
        }
        emit messageSeen(deviceName, in.status, in.number, in.value,
                         label + (direction > 0 ? QStringLiteral(" - up") : QStringLiteral(" - down")));
        emit commandTriggered(command, mapping.parameter, steps * info.wheelStep);
        break;
    }
    }
    SendLights(deviceName, mapping.lightValue, in, in.value);
}

} // namespace hl2::midi
