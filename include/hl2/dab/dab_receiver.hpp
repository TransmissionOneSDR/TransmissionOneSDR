#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "hl2/protocol2/p2_packets.hpp"   // IqSampleF

// DAB / DAB+ radio (2026-12-22): 2.048 MS/s I/Q in, station list and stereo audio out, through the dab-cmdline library (see
// src/hl2/dab/dab_cmdline.cmake). NOT yet tried on a real broadcast.
namespace hl2::dab {

constexpr int kSampleRateHz = 2048000;

struct Status {
    bool synced = false;                  // a DAB signal has been found
    int snrDb = 0;
    std::string ensemble;                 // the multiplex's name
    std::vector<std::string> services;    // station names as broadcast (trailing spaces included: pass them back to Select)
    std::string label;                    // the text a station sends with its programme
    int signalDataPercent = -1;           // how much of the multiplex's station information arrives intact
    int audioPercent = -1;                // how many of the selected station's audio frames arrive intact
    // About the station being played (from Select):
    int programType = 0;                  // ETSI programme type: 1 news, 10 pop music...
    int bitRate = 0;                      // kbit/s
    bool dabPlus = false;
    bool stereo = false;
    int sampleRate = 0;
    std::shared_ptr<const std::vector<std::uint8_t>> picture;   // the station's slideshow picture (JPEG or PNG), if it sends one
};

class Receiver {
public:
    /// Interleaved left/right 16-bit audio; called from the decoder's thread.
    using Audio = std::function<void(const std::int16_t* samples, std::size_t count, int rateHz)>;

    Receiver();
    ~Receiver();
    Receiver(const Receiver&) = delete;
    Receiver& operator=(const Receiver&) = delete;

    /// False when this program was built without the DAB library.
    [[nodiscard]] static bool Available();
    [[nodiscard]] bool Start(Audio audio);
    void Stop();
    /// Raw samples from the radio; the oldest are dropped when the decoder is two seconds behind.
    void Push(std::span<const hl2::protocol2::IqSampleF> samples);
    /// Plays one of Status::services. False when the multiplex has not yet said enough about it.
    [[nodiscard]] bool Select(const std::string& service);
    [[nodiscard]] Status Snapshot() const;

private:
    struct Impl;
    std::unique_ptr<Impl> _impl;
};

} // namespace hl2::dab
