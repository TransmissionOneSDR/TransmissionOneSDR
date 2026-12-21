#pragma once

#include <atomic>
#include <cstdint>
#include <deque>
#include <memory>
#include <functional>
#include <mutex>
#include <span>
#include <string>
#include <vector>

// ASIO device I/O via PortAudio's ASIO host API, 2026-08-16 (user: "go
// ahead with PortAudio" after weighing direct Steinberg SDK integration
// vs a wrapper - see a project note's
// sibling memory on this decision). Genuinely different shape from
// WasapiPlayer/WasapiCapture (two separate classes, one render endpoint
// + one capture endpoint, each independently selectable): a real ASIO
// driver only ever runs ONE engine instance system-wide, in+out together
// on the SAME device - you cannot mix an ASIO input from one interface
// with an ASIO output from another the way the WASAPI output/input combo
// boxes in Settings > Audio allow today. So this is one class, one
// selected driver, both directions.
//
// WDSP compliance (user: "make sure the port audio work is full
// compliant with the wdsp 2.00") - this class's own contract is
// deliberately IDENTICAL to WasapiPlayer::Enqueue/WasapiCapture's
// Callback, because WDSP itself never sees this class at all: RxChannel/
// TxChannel are constructed exactly as they already are for WASAPI (see
// MainWindow::SampleRate/TxBufferSize, main_window.hpp) and this class's
// only job is to feed/drain those same 48000Hz-mono-float32,
// exact-TxBufferSize(64)-sample-chunk contracts regardless of what the
// real ASIO driver's own native sample rate or buffer size happen to be -
// same resample-and-rechunk responsibility WasapiPlayer/WasapiCapture
// already carry for WASAPI's own mix-format constraints, just against a
// PortAudio/ASIO duplex stream instead of two separate WASAPI clients.
// WDSP's own TXA/RXA channel construction (RXA.c/TXA.c) is completely
// untouched by any of this - this is purely an I/O backend swap.
namespace hl2::freedv {
class Resampler;
}

namespace hl2::audio {

/// One enumerated ASIO driver (system-wide, from the Windows registry -
/// see ListAsioDrivers). `id` is the driver's own registered name, passed
/// straight to AsioDuplexDevice's `driverName` constructor parameter.
struct AsioDriverInfo {
    std::string id;
    std::string name;
};

/// Enumerates installed ASIO drivers (PortAudio's paASIO host API, itself
/// reading the same HKEY_LOCAL_MACHINE\SOFTWARE\ASIO registry drivers
/// list any ASIO host application would see) - empty if PortAudio wasn't
/// built with ASIO support, or no ASIO drivers are installed.
[[nodiscard]] std::vector<AsioDriverInfo> ListAsioDrivers();

/// Real channel counts for one ASIO driver, WITHOUT opening a stream -
/// for populating the Settings > Audio channel-pair pickers (see
/// AsioDuplexDevice's own inputChannel/outputChannel remarks) before the
/// user has connected at all. Returns {0, 0} if driverName doesn't
/// resolve to an installed driver.
struct AsioChannelCounts {
    int inputChannels = 0;
    int outputChannels = 0;
};
[[nodiscard]] AsioChannelCounts GetAsioChannelCounts(const std::string& driverName);

/// Which channel(s) of the input pair feed the mono capture stream - a
/// real interface's mic is often wired to only ONE physical channel, not
/// both (matches a known-good reference implementation's own "MIC source:
/// Left/Right/Both" radio buttons, see this project's own 2026-08-16 ASIO
/// screenshot review). Both averages the two, same downmix that
/// reference's own "Both" option and WasapiCapture's multi-channel
/// downmix both already do.
enum class AsioMicSource { Left, Right, Both };

/// Opens one ASIO driver in full duplex (capture in, playback out
/// together, as ASIO itself requires - see this header's own top
/// remarks) via PortAudio. Mirrors WasapiPlayer::Enqueue on the playback
/// side and WasapiCapture's Callback contract on the capture side, so
/// MainWindow can construct this in place of a WasapiPlayer+WasapiCapture
/// pair without RxChannel/TxChannel or any WDSP call site changing at
/// all - see this header's own "WDSP compliance" remarks.
class AsioDuplexDevice {
public:
    using CaptureCallback = std::function<void(std::span<const float> monoSamples)>;

    /// sampleRate: WDSP's own fixed DSP rate (MainWindow::SampleRate,
    /// 48000) - requested from the ASIO driver directly first (many real
    /// interfaces support arbitrary rates, unlike WASAPI shared mode's
    /// fixed mix format); if the driver rejects it, falls back to the
    /// driver's own default rate and resamples both directions, exactly
    /// like WasapiPlayer/WasapiCapture already do for WASAPI's own
    /// mix-format mismatches - WDSP itself never sees the difference
    /// either way. captureChunkSize: exact sample count per capture
    /// callback invocation (MainWindow::TxBufferSize, 64) - matches
    /// WasapiCapture's own chunkSize contract exactly, required because
    /// WDSP's TXA channel is buffer-size-strict (see TxChannel::Process's
    /// own remarks). driverName: an AsioDriverInfo::id from
    /// ListAsioDrivers(), or empty to open the first available driver.
    /// Throws std::runtime_error if no ASIO driver could be opened -
    /// unlike WasapiPlayer/WasapiCapture's "fall back to system default"
    /// behavior, there is no equivalent universal ASIO fallback (a stale/
    /// missing driver name is a genuine configuration error the caller
    /// must surface, not silently swallow).
    ///
    /// inputChannel/outputChannel: the FIRST channel of a stereo pair to
    /// open (0-based - 0 selects channels 1+2, 2 selects channels 3+4,
    /// etc.), via PortAudio's ASIO-specific channelSelectors extension
    /// (pa_asio.h) - the portable PaStreamParameters API alone can only
    /// ever address channels starting from 0. Matches a known-good
    /// reference implementation's own "IN pair"/"OUT pair" pickers (see
    /// this project's own 2026-08-16 ASIO screenshot review) - a real
    /// multi-channel interface's mic/monitor output are rarely wired to
    /// channels 1+2 specifically. micSource: which channel(s) of the
    /// INPUT pair actually feed the mono capture stream (a stereo pair is
    /// opened either way, since ASIO's channelSelectors addresses
    /// channels in pairs on most drivers - see ProcessDuplex's own
    /// remarks) - matches that reference implementation's own "MIC
    /// source: Left/Right/Both" radio buttons exactly.
    /// The OUTPUT pair always gets the same mono sample duplicated to
    /// both channels (matches WasapiPlayer's own "duplicated across
    /// every output channel" convention).
    AsioDuplexDevice(
        int sampleRate, size_t captureChunkSize, CaptureCallback captureCallback, const std::string& driverName = {},
        int inputChannel = 0, int outputChannel = 0, AsioMicSource micSource = AsioMicSource::Both, int bufferFrames = 0, int deviceSampleRate = 0);
    // deviceSampleRate: the rate to run the ASIO driver at (e.g. 96000 or 192000); 0 = same as sampleRate. Audio is converted to and from
    // sampleRate with the polyphase resampler. If the driver refuses it, sampleRate and then the driver default are tried.
    // bufferFrames (2026-10-13, user: the MOTU M2 should run at 64): the ASIO buffer size to ask the driver for, in frames;
    // 0 = the driver's own preferred size. The driver may round it to a size it supports - NativeBufferFrames() reports what it
    // really runs at.
    ~AsioDuplexDevice();

    AsioDuplexDevice(const AsioDuplexDevice&) = delete;
    AsioDuplexDevice& operator=(const AsioDuplexDevice&) = delete;

    /// Enqueues one batch of mono float32 samples for playback - identical
    /// contract to WasapiPlayer::Enqueue (same overflow-discards-oldest
    /// behavior, see that header's own remarks).
    void Enqueue(std::span<const float> monoSamples);

    /// In-app output volume, 0.0-1.0 - same software-gain-before-the-
    /// device convention as WasapiPlayer::SetVolume.
    void SetVolume(float volume);
    [[nodiscard]] float Volume() const noexcept { return _volume.load(); }

    /// Friendly name of the ASIO driver actually opened - for diagnostics/
    /// UI display, matches WasapiPlayer/WasapiCapture's own DeviceName().
    [[nodiscard]] const std::string& DriverName() const noexcept { return _driverName; }

    /// Real negotiated buffer size the ASIO driver is actually running
    /// (device-controlled, NOT chosen by this app - see ASIOGetBufferSize
    /// in the SDK docs) - diagnostics only, WDSP never sees this value.
    [[nodiscard]] int NativeBufferFrames() const noexcept { return _nativeBufferFrames; }
    [[nodiscard]] int NativeSampleRate() const noexcept { return _nativeSampleRate; }

    // Public forward declaration (definition is private to the .cpp) -
    // same pimpl pattern as WasapiPlayer::Impl/WasapiCapture::Impl, see
    // either header's own remarks.
    struct Impl;

    // Called from PortAudio's own stream callback thread via a plain
    // free-function trampoline in asio_device.cpp (PaStreamCallback is a C
    // function pointer type - no member-function-pointer or closure
    // capture is possible, unlike WasapiPlayer::RenderThreadMain/
    // WasapiCapture::CaptureThreadMain's own std::thread lambdas, which is
    // why this must be public rather than private+friend for one
    // translation unit). Not meant to be called directly by any other
    // code - both directions share PortAudio's single duplex callback
    // here, instead of WasapiPlayer/WasapiCapture's two independent
    // threads.
    void ProcessDuplex(const float* in, float* out, unsigned long frameCount);

private:
    int _sampleRate; // WDSP's fixed rate - what Enqueue/CaptureCallback both operate at
    size_t _captureChunkSize;
    CaptureCallback _captureCallback;
    AsioMicSource _micSource;

    int _nativeSampleRate = 0;
    int _nativeBufferFrames = 0;
    std::string _driverName;

    Impl* _impl;

    std::atomic<float> _volume{1.0f};

    // Playback side - mono, at _sampleRate, drained (resampled to
    // _nativeSampleRate on the fly) by ProcessDuplex. Same
    // discard-oldest-on-overflow policy as WasapiPlayer's own _buffer.
    std::mutex _playbackMutex;
    std::deque<float> _playbackBuffer;
    double _playbackResamplePos = 0.0;
    static constexpr size_t MaxBufferedFrames = 96000; // 2s at 48kHz, matches WasapiPlayer's own bound

    // Capture side - only ever touched from ProcessDuplex (single
    // producer), matching WasapiCapture's own "no locking needed" note.
    std::unique_ptr<hl2::freedv::Resampler> _captureResampler;    // device rate -> _sampleRate (null when the rates match)
    std::unique_ptr<hl2::freedv::Resampler> _playbackResampler;   // _sampleRate -> device rate, used under _playbackMutex (null when equal)
    std::vector<float> _captureMono;
    std::vector<float> _playbackResampled;
    double _captureResamplePos = 0.0;
    std::vector<float> _capturePending; // mono, at _sampleRate, awaiting exact-chunkSize delivery
};

} // namespace hl2::audio
