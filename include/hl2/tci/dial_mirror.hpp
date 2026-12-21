#pragma once

#include <string>

// What the Loupedeck CT's round screen is showing, as the T1 dial screen on it reports it (nn_dial_face, 2026-11-30), so the
// layout window can show the same thing. It is only ever drawn: nothing in it is acted on.
namespace hl2::tci {

struct DialMirror {
    std::string screen;     // "rx1", "volume", "rx2" or "rotator"
    std::string header;
    std::string main;
    std::string middle;
    std::string footer;
    int ringPermille = -1;  // 0..1000; below 0 = no ring
    int redPermille = 1000; // the ring is red past this
    int style = 0;          // main line: 0 white, 1 green (live), 2 red (transmitting)
    bool compass = false;
    int azimuth = -1;       // 0..359; below 0 = unknown
    int wanted = -1;        // 0..359; below 0 = none
    bool operator==(const DialMirror&) const = default;
};

} // namespace hl2::tci
