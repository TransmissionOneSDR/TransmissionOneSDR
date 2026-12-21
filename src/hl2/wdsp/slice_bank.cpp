#include "hl2/wdsp/slice_bank.hpp"

#include <algorithm>
#include <cmath>

namespace hl2::wdsp {

namespace {
// Which way WDSP's shift stage has to turn to bring a station that is `offset` above RX1's frequency to the middle of the channel: with the same sign as the offset
// (measured: WDSP passes a station above the tuned frequency with a positive USB passband and no shift, and a shift of +offset brings one that far above to there).
// The "SliceBank brings a station ..." test fails if this is the wrong way round.
constexpr double kShiftSign = 1.0;
}  // namespace

SliceBank::SliceBank(int firstChannel, int wireSampleRate, int audioSampleRate, int wireBufferSize)
    : _firstChannel(firstChannel), _wireRate(wireSampleRate), _audioRate(audioSampleRate), _wireBufferSize(wireBufferSize) {}

double SliceBank::ShiftFor(double offsetHz) { return kShiftSign * offsetHz; }

double SliceBank::MaxOffsetHz() const { return _wireRate * 0.5 * 0.92; }

void SliceBank::SetMainFrequency(double hz) {
    std::lock_guard lock(_mutex);
    _mainHz = hz;
}

bool SliceBank::InSpan(double frequencyHz) const {
    std::lock_guard lock(_mutex);
    return std::abs(frequencyHz - _mainHz) <= MaxOffsetHz();
}

bool SliceBank::AnyEnabled() const {
    std::lock_guard lock(_mutex);
    return std::any_of(_slices.begin(), _slices.end(), [](const Slice& s) { return s.settings.enabled; });
}

SliceSettings SliceBank::Settings(int index) const {
    if (index < 0 || index >= kMaxSlices) return {};
    std::lock_guard lock(_mutex);
    return _slices[static_cast<size_t>(index)].settings;
}

void SliceBank::Configure(int index, const SliceSettings& settings) {
    if (index < 0 || index >= kMaxSlices) return;
    // Building an RxChannel (OpenChannel + filter plans) takes a while, and ProcessAndMix holds the same mutex on the RX audio thread: create it
    // before taking the lock so switching a slice on does not stall the receive audio.
    std::unique_ptr<RxChannel> fresh;
    bool needChannel = false;
    {
        std::lock_guard lock(_mutex);
        needChannel = settings.enabled && !_slices[static_cast<size_t>(index)].channel;
    }
    if (needChannel) {
        fresh = std::make_unique<RxChannel>(_firstChannel + index, _wireRate, _audioRate, _wireBufferSize);
        fresh->SetPanelGain1(1.0);   // WDSP's own default is +12 dB; RX1 resets it to unity and so does every slice
        fresh->SetAgcMode(AgcMode::Medium);
    }
    std::lock_guard lock(_mutex);
    Slice& slice = _slices[static_cast<size_t>(index)];
    if (fresh && !slice.channel) {
        slice.channel = std::move(fresh);
        slice.appliedShiftHz = 1e12;
    }
    if (slice.channel) {
        if (settings.mode != slice.settings.mode || !slice.settings.enabled) slice.channel->SetMode(settings.mode);
        if (settings.mode != slice.settings.mode || settings.filterLowHz != slice.settings.filterLowHz || settings.filterHighHz != slice.settings.filterHighHz || !slice.settings.enabled) {
            slice.channel->SetFilterBandwidth(settings.filterLowHz, settings.filterHighHz);
        }
    }
    slice.settings = settings;
}

void SliceBank::ProcessAndMix(const IqBuffers& wireIn, std::vector<float>& mixAudio) {
    std::lock_guard lock(_mutex);
    for (Slice& slice : _slices) {
        if (!slice.settings.enabled || !slice.channel) continue;
        const double offset = slice.settings.frequencyHz - _mainHz;
        if (std::abs(offset) > MaxOffsetHz()) continue;   // outside what the radio delivers: silent until RX1 is retuned back near it
        const double shift = ShiftFor(offset);
        if (std::abs(shift - slice.appliedShiftHz) > 0.4) {
            slice.channel->SetIfShift(shift);
            slice.appliedShiftHz = shift;
        }
        slice.channel->ProcessInto(wireIn, slice.out);
        const size_t n = std::min(slice.out.I.size(), mixAudio.size());
        const float gain = static_cast<float>(slice.settings.volume);
        for (size_t i = 0; i < n; ++i) mixAudio[i] += gain * slice.out.I[i];
    }
}

} // namespace hl2::wdsp
