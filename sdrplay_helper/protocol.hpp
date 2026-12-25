// SPDX-License-Identifier: MIT
// The messages between t1-sdrplay-helper and the program that starts it (README.md). Plain C++, no dependencies.
#pragma once

#include <cstdint>

namespace t1sdrplay::protocol {

constexpr const char* kVersion = "1";
constexpr std::uint32_t kLargestPayload = 1u << 22;   // anything longer means the stream is broken

enum class Type : std::uint32_t { Ready = 1, Error = 2, Started = 3, Stopped = 4, Samples = 5, Overload = 6,
                             FloatSamples = 7,     // 7: only the RX-888 and RTL-SDR helpers (usb_helpers/)
                             Wide = 8 };           // two doubles (centre Hz, span Hz), then float dB values, lowest frequency first

struct Header {
    std::uint32_t type = 0;
    std::uint32_t length = 0;
};
static_assert(sizeof(Header) == 8);

} // namespace t1sdrplay::protocol
