#pragma once

#include <memory>
#include <span>
#include <string>
#include <vector>

#include "hl2/protocol2/p2_packets.hpp"   // IqSampleF

// 433 MHz (and 868 MHz) wireless sensors - weather stations, thermometers, energy and tyre monitors - decoded by rtl_433's device
// decoders (third_party/rtl_433, GPL-2.0-or-later), 2026-12-22. Takes I/Q at 2.0 MS/s and reduces it to the 250 kS/s they expect.
namespace hl2::sensors {

struct Reading {
    std::string model;
    std::string id;
    std::string values;
};

class Decoder {
public:
    Decoder();
    ~Decoder();
    Decoder(const Decoder&) = delete;
    Decoder& operator=(const Decoder&) = delete;

    [[nodiscard]] static bool Available();   // false when built without third_party/rtl_433
    void Feed(std::span<const hl2::protocol2::IqSampleF> samples, std::vector<Reading>& out);

private:
    struct Impl;
    std::unique_ptr<Impl> _impl;
};

} // namespace hl2::sensors
