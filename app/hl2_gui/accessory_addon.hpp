#pragma once

#include <functional>

#include <QString>

#include "optional_hardware.hpp"

namespace hl2::gui {

/// One optional accessory (amplifier, antenna switch, tuner, rotator) as the rest of the program switches it on and off.
/// Whether it is wanted is OptionalDeviceEnabled(device). A plugin loader would add its own entries to the same list; its control
/// screen and any transmit safety checks are not part of this and would still have to be designed.
struct AccessoryAddon {
    OptionalDevice device;
    QString label;                        // as shown in Settings > External Devices > Optional hardware
    std::function<void()> connectSaved;   // at start-up: connects with the saved address or port, if there is one (empty = never by itself)
    std::function<void()> disconnect;     // drops the connection, if any
};

} // namespace hl2::gui
