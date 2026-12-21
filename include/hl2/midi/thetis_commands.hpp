#pragma once

#include <vector>

#include "hl2/midi/midi_command.hpp"

// Thetis's own MIDI command list, 2026-11-27 (user: MIDI to work the way Thetis does it). The whole list is shown in the MIDI
// setup window; a command with no link to a feature of this app is shown as unavailable.
namespace hl2::midi {

struct ThetisCommand {
    int id;
    const char* name;        // Thetis's internal name
    const char* displayName; // what Thetis calls it on screen
    MidiControlType type;
};

/// A Thetis command this app has a feature for. bandName is set for the band buttons: their parameter is the band's place in
/// this app's own band list, so it is looked up by name.
struct ThetisLink {
    int thetisId;
    MidiCommandId command;
    int parameter;
    const char* bandName;
};

const std::vector<ThetisCommand>& ThetisCommands();
const std::vector<ThetisLink>& ThetisLinks();
const ThetisCommand* FindThetisCommand(int thetisId);
const ThetisLink* FindThetisLink(int thetisId);

} // namespace hl2::midi
