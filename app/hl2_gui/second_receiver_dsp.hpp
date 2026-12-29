#pragma once

#include <memory>
#include <mutex>
#include <vector>

#include "hl2/audio/wfm_demod.hpp"
#include "hl2/protocol2/p2_packets.hpp"   // IqSampleF
#include "hl2/wdsp/spectrum_analyzer.hpp"
#include "hl2/wdsp/wdsp_channel.hpp"

namespace hl2::gui {

// The demodulator and spectrum of the second receiver: 192 kHz I/Q from a USB receiver in, 48 kHz sound and a spectrum out.
// Push() comes from the receiver's reading thread; everything else from the window's thread.
class SecondReceiverDsp {
public:
    static constexpr int kWireRateHz = 192000;
    static constexpr int kAudioRateHz = 48000;
    static constexpr int kBlock = 4096;      // as RX1's
    static constexpr int kPixels = 1600;

    SecondReceiverDsp();   // throws when the DSP cannot be set up
    ~SecondReceiverDsp();

    void SetMode(hl2::wdsp::RxMode mode, double lowHz, double highHz);
    void SetWideFm(bool on);   // broadcast FM: the sound comes from its own demodulator (mono)
    // Adds any whole blocks of sound to `audio`, which is not cleared.
    void Push(const std::vector<hl2::protocol2::IqSampleF>& samples, std::vector<float>& audio);
    // False when there is no new spectrum yet. `lowHz` and `highHz` are the offsets from the tuned frequency that it covers.
    [[nodiscard]] bool Spectrum(std::vector<float>& db, double& lowHz, double& highHz);
    void SetZoomPan(double zoom, double pan);   // both 0..1
    [[nodiscard]] double SignalDb();

private:
    std::mutex _mutex;
    std::unique_ptr<hl2::wdsp::RxChannel> _rx;
    std::unique_ptr<hl2::wdsp::SpectrumAnalyzer> _analyzer;
    hl2::wdsp::IqBuffers _in, _out;
    std::size_t _filled = 0;
    bool _wideFm = false;
    hl2::audio::WfmDemodulator _wfm;
};

} // namespace hl2::gui
