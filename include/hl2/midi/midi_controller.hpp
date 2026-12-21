#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <tuple>
#include <vector>

#include <QByteArray>
#include <QObject>
#include <QString>
#include <QStringList>

#include "hl2/midi/midi_command.hpp"
#include "hl2/midi/midi_engine.hpp"
#include "hl2/midi/midi_mapping.hpp"

class RtMidiIn;
class RtMidiOut;

// See midi_command.hpp's own top-of-file remarks for the full feature
// background/scope. This class owns the RtMidi device handles and turns raw
// MIDI bytes into MidiCommandId dispatches (MainWindow::OnMidiCommandTriggered).
// 2026-11-27, the way Thetis does it: any number of controllers at once, a
// button's release is read too, and controller lights can be written back.
namespace hl2::midi {

class MidiController : public QObject {
    Q_OBJECT

public:
    explicit MidiController(QObject* parent = nullptr);
    ~MidiController() override;

    MidiController(const MidiController&) = delete;
    MidiController& operator=(const MidiController&) = delete;

    /// The MIDI input ports present now.
    static std::vector<QString> AvailablePorts();

    /// Opens a port by name (a different port number after re-plugging still matches). False if it is not there or another
    /// program has it.
    bool Open(const QString& portName);
    void Close(const QString& portName);
    void CloseAll();
    [[nodiscard]] bool IsOpen(const QString& portName) const;
    [[nodiscard]] QStringList OpenDevices() const;

    /// The controllers the operator has chosen to use (saved), and opening whichever of them are plugged in.
    [[nodiscard]] static QStringList ChosenDevices();
    void SetDeviceChosen(const QString& portName, bool chosen); // saves the choice and opens or closes the port
    void OpenChosenDevices();

    /// Replaces the active mapping table; takes effect on the next message.
    void SetMappings(std::vector<MidiMapping> mappings);
    [[nodiscard]] const std::vector<MidiMapping>& Mappings() const { return _mappings; }

    /// While learning, no message does anything (so setting up can never key the transmitter); each one is only reported.
    void SetLearning(bool learning) { _learning = learning; }
    [[nodiscard]] bool IsLearning() const { return _learning; }

    /// Lets the controller lights show whether an on/off function is on. Returns nullopt for anything that is not on/off.
    using StateQuery = std::function<std::optional<bool>(MidiCommandId, int parameter)>;
    void SetStateQuery(StateQuery query) { _stateQuery = std::move(query); }

    /// How many VFO wheel messages make one tuning step (1 to 50, saved).
    [[nodiscard]] int WheelMessagesPerStep() const { return _messagesPerStep; }
    void SetWheelMessagesPerStep(int count);

    /// Handles one raw message from a device. The device callbacks come through here; tests call it directly.
    void ProcessMessage(const QString& deviceName, int status, int data1, int data2);

    /// Sends a light string to a device, as if the given message had just arrived. Used for the "Test lights" button.
    void SendLights(const QString& deviceName, const QString& lightString, const MidiIncoming& incoming, int value);

signals:
    void devicesChanged();
    void messagesPerStepChanged(int count);
    /// Every readable message, for the diagnostics view. `result` says in words what was done with it.
    void messageSeen(const QString& deviceName, int status, int number, int value, const QString& result);
    /// Learn mode only.
    void messageLearned(const QString& deviceName, int channel, hl2::midi::MidiMessageType type, int ccOrNote, int value);
    /// Every light message written (or that would be, with no output port).
    void lightSent(const QString& deviceName, const QByteArray& bytes);
    /// A mapped command fired. value depends on the command's type: Button -> 1.0 on a press (a release never fires),
    /// AbsoluteKnob -> scaled into the command's rangeMin..rangeMax, RelativeWheel -> steps (sign gives the direction)
    /// times wheelStep.
    void commandTriggered(hl2::midi::MidiCommandId command, int parameter, double value);

private:
    struct Port;
    static void RtMidiCallback(double timeStamp, std::vector<unsigned char>* message, void* userData);
    void RebuildLookup();
    [[nodiscard]] Port* FindPort(const QString& portName) const;
    void SendButtonLights(const QString& deviceName, const MidiMapping& mapping, const MidiIncoming& incoming);
    [[nodiscard]] bool RunOwnCommand(MidiCommandId command);

    std::vector<std::unique_ptr<Port>> _ports;
    bool _learning = false;
    bool _swapVfoWheels = false;
    int _messagesPerStep = 1;
    StateQuery _stateQuery;
    std::vector<MidiMapping> _mappings;
    // (device, channel, messageType, number) -> index into _mappings.
    std::map<std::tuple<QString, int, int, int>, size_t> _lookup;
    // Per VFO wheel: the direction being turned and how many messages have arrived toward the next step.
    std::map<std::tuple<QString, int, int>, std::pair<int, int>> _wheelCounts;
};

} // namespace hl2::midi
