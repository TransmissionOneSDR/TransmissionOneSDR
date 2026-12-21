#include <set>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "hl2/hardware/juma_controller.hpp"
#include "hl2/hardware/station_step.hpp"
#include "hl2/midi/midi_command.hpp"

// The amplifier's transmit lock and the single-button stepping used by MIDI (2026-11-30). No hardware: the controller is never
// connected, so nothing is sent; what is checked is which requests it refuses.

using namespace hl2::hardware;

TEST_CASE("The amplifier refuses to be switched while changes are blocked", "[amplifier][safety]") {
    JumaController amplifier;
    bool transmitting = true;
    amplifier.SetChangeBlocker([&] { return transmitting; });

    CHECK(amplifier.ChangesBlocked());
    CHECK_FALSE(amplifier.SetOperate(true));
    CHECK_FALSE(amplifier.SetBand(5));
    CHECK_FALSE(amplifier.SetGain(2));
    CHECK(amplifier.SetOperate(false));   // Standby is always allowed

    transmitting = false;
    CHECK_FALSE(amplifier.ChangesBlocked());
    CHECK(amplifier.SetOperate(true));
    CHECK(amplifier.SetBand(5));
    CHECK(amplifier.SetGain(2));
}

TEST_CASE("Antenna Next and Previous wrap round and never switch the selected antenna off", "[antenna][safety]") {
    const std::vector<bool> second{false, true, false, false};
    CHECK(StepAntennaPort(second, 1) == 2);
    CHECK(StepAntennaPort(second, -1) == 0);
    CHECK(StepAntennaPort({false, false, false, true}, 1) == 0);
    CHECK(StepAntennaPort({true, false, false, false}, -1) == 3);
    CHECK(StepAntennaPort({false, false, false}, 1) == 0);   // none selected
    CHECK(StepAntennaPort({false, false, false}, -1) == 2);
    CHECK_FALSE(StepAntennaPort({true}, 1));                 // choosing it again would switch it off
    CHECK_FALSE(StepAntennaPort({true, true}, 1));
    CHECK_FALSE(StepAntennaPort({}, 1));
    CHECK_FALSE(StepAntennaPort(second, 0));
}

TEST_CASE("A second antenna step waits until the switch has confirmed the first", "[antenna][safety]") {
    AntennaStepGate gate;
    const std::vector<bool> before{true, false, false};
    CHECK_FALSE(gate.Waiting(before, 1000));
    gate.Sent(1, 1000);
    CHECK(gate.Waiting(before, 1100));                          // pressing now would toggle port 1 off again
    CHECK_FALSE(gate.Waiting({false, true, false}, 1200));      // confirmed
    CHECK_FALSE(gate.Waiting(before, 1000 + AntennaStepGate::kGiveUpMs));
}

TEST_CASE("Amplifier band steps stop at each end", "[amplifier]") {
    CHECK(StepAmplifierBand(5, 1) == 6);
    CHECK(StepAmplifierBand(5, -1) == 4);
    CHECK_FALSE(StepAmplifierBand(9, 1));
    CHECK_FALSE(StepAmplifierBand(1, -1));
    CHECK_FALSE(StepAmplifierBand(0, 1));   // the amplifier has not reported a band
    CHECK_FALSE(StepAmplifierBand(10, -1));
    CHECK_FALSE(StepAmplifierBand(5, 2));
}

TEST_CASE("The station MIDI actions are on the end of the saved list", "[midi][amplifier]") {
    using hl2::midi::MidiCommandId;
    const auto& commands = hl2::midi::AllMidiCommands();
    // The numbers are saved in the settings: the older ids must not move.
    CHECK(static_cast<int>(MidiCommandId::AmpOperateToggle) == static_cast<int>(MidiCommandId::CwSpeedWheel) + 1);
    CHECK(static_cast<int>(MidiCommandId::RotatorStop) == static_cast<int>(MidiCommandId::AntennaPrevious) + 1);
    CHECK(static_cast<int>(MidiCommandId::RxMuteToggle) == static_cast<int>(MidiCommandId::VoiceKeyerStop) + 1);
    CHECK(commands.back().id == MidiCommandId::RxMuteToggle);
    const std::set<MidiCommandId> numbered{MidiCommandId::AmpGainSelectDirect};
    for (int id = static_cast<int>(MidiCommandId::AmpOperateToggle); id <= static_cast<int>(MidiCommandId::AntennaPrevious); ++id) {
        const auto& info = hl2::midi::GetMidiCommandInfo(static_cast<MidiCommandId>(id));
        INFO(info.displayName);
        CHECK(std::string(info.category) == "Hardware");
        CHECK(info.type == hl2::midi::MidiControlType::Button);
        CHECK(info.isParameterized == numbered.contains(info.id));
    }
}

TEST_CASE("A rotator step never wraps round north", "[rotator][safety]") {
    CHECK(StepRotatorHeading(100, 10, 1) == 110);
    CHECK(StepRotatorHeading(100, 10, -1) == 90);
    CHECK(StepRotatorHeading(355, 10, 1) == 359);
    CHECK(StepRotatorHeading(5, 10, -1) == 0);
    CHECK_FALSE(StepRotatorHeading(359, 10, 1));
    CHECK_FALSE(StepRotatorHeading(0, 10, -1));
    CHECK(StepRotatorHeading(360, 10, -1) == 349);   // some controllers report 360
    CHECK_FALSE(StepRotatorHeading(100, 0, 1));
    CHECK_FALSE(StepRotatorHeading(100, 181, 1));
    CHECK_FALSE(StepRotatorHeading(-1, 10, 1));
    CHECK_FALSE(StepRotatorHeading(100, 10, 0));
}

TEST_CASE("Quick rotator presses add up; later ones start from where the aerial points", "[rotator]") {
    RotatorStepMemory memory;
    CHECK(memory.From(100, 0, 1000) == 100);
    memory.Sent(110, 1000);
    CHECK(memory.From(101, 110, 1500) == 110);                                // still turning: add to the heading asked for
    CHECK(memory.From(101, 250, 1500) == 101);                                // another control chose a heading since
    CHECK(memory.From(104, 110, 1000 + RotatorStepMemory::kAddUpMs) == 104);  // too long ago
    memory.Sent(110, 5000);
    memory.Clear();                                                            // Stop
    CHECK(memory.From(103, 110, 5100) == 103);
}

TEST_CASE("The rotator, recording and voice keyer MIDI actions are buttons with the numbers they need", "[midi][rotator]") {
    using hl2::midi::MidiCommandId;
    const std::set<MidiCommandId> numbered{MidiCommandId::RotatorTurnRight, MidiCommandId::RotatorTurnLeft,
                                           MidiCommandId::RotatorGoHeading, MidiCommandId::ReplayRecent, MidiCommandId::VoiceKeyerPlay};
    for (int id = static_cast<int>(MidiCommandId::RotatorStop); id <= static_cast<int>(MidiCommandId::VoiceKeyerStop); ++id) {
        const auto& info = hl2::midi::GetMidiCommandInfo(static_cast<MidiCommandId>(id));
        INFO(info.displayName);
        CHECK(info.type == hl2::midi::MidiControlType::Button);
        CHECK(info.isParameterized == numbered.contains(info.id));
    }
    CHECK(std::string(hl2::midi::GetMidiCommandInfo(MidiCommandId::VoiceKeyerPlay).displayName).find("transmits") != std::string::npos);
}