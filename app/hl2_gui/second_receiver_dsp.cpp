#include "second_receiver_dsp.hpp"

#include <algorithm>

namespace hl2::gui {

namespace {
// DSP channel and analyzer numbers that nothing else uses (RX1 0, TX 1, RX2 2, the mic check 29; analyzers 0..2).
constexpr int kChannel = 8;
constexpr int kDisplay = 10;
} // namespace

SecondReceiverDsp::SecondReceiverDsp() {
    // A USB receiver's samples come in bursts: wait for each block of sound (see SetBlockForOutputDefault).
    const bool before = hl2::wdsp::RxChannel::BlockForOutputDefault();
    hl2::wdsp::RxChannel::SetBlockForOutputDefault(true);
    try {
        _rx = std::make_unique<hl2::wdsp::RxChannel>(kChannel, kWireRateHz, kAudioRateHz, kBlock);
    } catch (...) {
        hl2::wdsp::RxChannel::SetBlockForOutputDefault(before);
        throw;
    }
    hl2::wdsp::RxChannel::SetBlockForOutputDefault(before);
    _analyzer = std::make_unique<hl2::wdsp::SpectrumAnalyzer>(kDisplay, kWireRateHz, kBlock, /*fftSize=*/16384, /*frameRate=*/15, kPixels);
    _analyzer->SetAverageMode(3, 0.12);
    _rx->SetAgcMode(hl2::wdsp::AgcMode::Medium);
    _in.I.resize(kBlock);
    _in.Q.resize(kBlock);
    SetMode(hl2::wdsp::RxMode::Usb, 300.0, 2700.0);
}

SecondReceiverDsp::~SecondReceiverDsp() = default;

void SecondReceiverDsp::SetMode(hl2::wdsp::RxMode mode, double lowHz, double highHz) {
    std::lock_guard lock(_mutex);
    _rx->SetMode(mode);
    _rx->SetFilterBandwidth(lowHz, highHz);
}

void SecondReceiverDsp::SetWideFm(bool on) {
    std::lock_guard lock(_mutex);
    _wideFm = on;
}

void SecondReceiverDsp::Push(const std::vector<hl2::protocol2::IqSampleF>& samples, std::vector<float>& audio) {
    std::lock_guard lock(_mutex);
    for (const auto& s : samples) {
        _in.I[_filled] = s.i;
        _in.Q[_filled] = -s.q;   // the way round the Hermes Lite 2 sends it, as radio_link.cpp does for RX1
        if (++_filled < static_cast<std::size_t>(kBlock)) continue;
        _filled = 0;
        _analyzer->Feed(_in.I, _in.Q);
        _rx->ProcessInto(_in, _out);
        // WDSP still runs for the meter; it works at 48 kHz, too narrow for a broadcast station.
        if (_wideFm) _wfm.Process(_in.I, _in.Q, audio);
        else audio.insert(audio.end(), _out.I.begin(), _out.I.end());
    }
}

bool SecondReceiverDsp::Spectrum(std::vector<float>& db, double& lowHz, double& highHz) {
    std::lock_guard lock(_mutex);
    if (!_analyzer->GetPixels(db)) return false;
    const auto range = _analyzer->GetVisibleOffsetRangeHz(kWireRateHz);
    lowHz = range.first;
    highHz = range.second;
    return true;
}

void SecondReceiverDsp::SetZoomPan(double zoom, double pan) {
    std::lock_guard lock(_mutex);
    _analyzer->SetZoomPan(std::clamp(zoom, 0.0, 1.0), std::clamp(pan, 0.0, 1.0));
}

double SecondReceiverDsp::SignalDb() {
    std::lock_guard lock(_mutex);
    return _rx->GetMeter(hl2::wdsp::RxaMeterType::SAv);
}

} // namespace hl2::gui
