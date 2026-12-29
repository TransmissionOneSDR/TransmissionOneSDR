#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "hl2/acars/decoder.hpp"          // Message
#include "hl2/protocol2/p2_packets.hpp"   // IqSampleF

// VDL Mode 2 (aircraft data link, 136.975 MHz in Europe) receive, 2026-12-22. The demodulator, header code, de-scrambler and
// de-interleaver are ported from dumpvdl2 by Tomasz Lemiech (GPL 3 or later, third_party/dumpvdl2/src/demod.c, decode.c,
// bitstream.c, avlc.c), with its copy of Phil Karn's Reed-Solomon decoder (LGPL, third_party/dumpvdl2/src/libfec). Only the
// ACARS messages carried over the link are reported; other frames are counted.
namespace hl2::vdl2 {

class Decoder {
public:
    Decoder();
    ~Decoder();
    Decoder(const Decoder&) = delete;
    Decoder& operator=(const Decoder&) = delete;

    /// 192 kHz I/Q with the channel 50 kHz ABOVE the tuned frequency (kOffsetHz), away from the receiver's own centre spike.
    void Feed(std::span<const hl2::protocol2::IqSampleF> samples, std::vector<hl2::acars::Message>& out);
    [[nodiscard]] std::uint64_t Frames() const;   // link frames with a good check sum

    static constexpr double kOffsetHz = 50000.0;

private:
    struct Impl;
    std::unique_ptr<Impl> _impl;
};

} // namespace hl2::vdl2
