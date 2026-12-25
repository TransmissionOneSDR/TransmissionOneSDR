#pragma once

#include <optional>

#include <array>
#include <memory>
#include <mutex>
#include <vector>

#include "hl2/wdsp/wdsp_channel.hpp"

namespace hl2::wdsp {

/// One extra receiver ("slice") on RX1's panadapter: a station elsewhere in the span RX1's radio receiver already delivers, listened to on its own frequency,
/// mode and filter at the same time as RX1.
struct SliceSettings {
    bool enabled = false;
    double frequencyHz = 0.0;        // the absolute RF frequency the slice listens on
    RxMode mode = RxMode::Usb;
    double filterLowHz = 150.0;      // the passband edges as RX1 would use them for this mode (the caller computes them, as ComputeRxFilterEdges does)
    double filterHighHz = 2850.0;
    double volume = 1.0;             // linear gain on this slice's audio before it is added to RX1's
    bool nr = false;                 // noise reduction on this slice alone: WDSP's NR, NR2 and NNR, at their built-in settings
    bool nr2 = false;
    bool nnr = false;
};

/// Software slices: each is its own WDSP receive channel fed the SAME wire-rate I/Q block as RX1, with WDSP's shift stage moving the slice's frequency to the middle of
/// the channel, so no extra hardware receiver and no extra bandwidth are used - a slice has to lie inside the span the radio delivers around RX1's frequency.
/// Their audio is added to RX1's (mono). Settings come from the GUI thread, ProcessAndMix runs on the receive thread; a mutex covers both.
class SliceBank {
public:
    static constexpr int kMaxSlices = 3;

    /// The signal inside this slice's filter as WDSP reads it (its S-meter value, before any calibration); empty when the slice is off or
    /// outside the span, where there is nothing to read.
    [[nodiscard]] std::optional<double> SignalDb(int index) const;

    /// firstChannel: the WDSP channel number of slice 0 (the next kMaxSlices - 1 numbers must be free); the rates and the wire block size are RX1's own.
    SliceBank(int firstChannel, int wireSampleRate, int audioSampleRate, int wireBufferSize);

    /// Creates the slice's WDSP channel the first time it is enabled.
    void Configure(int index, const SliceSettings& settings);
    [[nodiscard]] SliceSettings Settings(int index) const;
    /// RX1's current frequency: the slices' shifts are worked out from it.
    void SetMainFrequency(double hz);
    /// True when the frequency lies inside the span the radio delivers around RX1's frequency (with a margin for the filter edge).
    [[nodiscard]] bool InSpan(double frequencyHz) const;
    /// The most a slice may be away from RX1's frequency, either way.
    [[nodiscard]] double MaxOffsetHz() const;
    /// True while any slice is enabled (the receive thread skips the call when none is).
    [[nodiscard]] bool AnyEnabled() const;
    /// WDSP shift that brings a station `offsetHz` away from RX1's frequency to the middle of the channel.
    [[nodiscard]] static double ShiftFor(double offsetHz);

    /// Receive thread: runs `wireIn` (RX1's block) through every enabled slice that lies in the span and adds each one's audio, times its volume, into `mixAudio`
    /// (the audio-rate block RX1 produced; samples beyond its end are ignored).
    void ProcessAndMix(const IqBuffers& wireIn, std::vector<float>& mixAudio);

private:
    struct Slice {
        SliceSettings settings;
        std::unique_ptr<RxChannel> channel;
        double appliedShiftHz = 1e12;   // what the channel's shift stage was last given (1e12 = nothing yet)
        IqBuffers out;
    };
    int _firstChannel;
    int _wireRate;
    int _audioRate;
    int _wireBufferSize;
    mutable std::mutex _mutex;
    double _mainHz = 0.0;
    std::array<Slice, kMaxSlices> _slices;
};

} // namespace hl2::wdsp
