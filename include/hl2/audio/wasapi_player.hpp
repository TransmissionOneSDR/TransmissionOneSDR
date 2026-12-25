#pragma once

#include "hl2/audio/clock_matcher.hpp"
#include <atomic>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <vector>

namespace hl2::freedv {
class Resampler;
}

// Preserves the fix for two real hardware bugs found previously:
// (1) target the WASAPI default MULTIMEDIA RENDER endpoint explicitly
// (matches Windows Settings > Sound > Output), not whatever WinMM's
// arbitrary device-0 enumeration would pick; (2) volume is a SOFTWARE gain
// applied to the samples, never the OS/device master volume endpoint
// (WasapiOut.Volume in NAudio - and the raw IAudioEndpointVolume COM
// interface underneath it - controls the same slider as the system volume
// control, not a per-app level).
namespace hl2::audio {

/// Plays a continuous stream of mono float32 audio pushed in small chunks
/// (WDSP buffer-size batches) via WASAPI shared mode against the current
/// Windows default multimedia render endpoint. Not ported from NAudio -
/// calls the same native Windows Core Audio COM interfaces NAudio itself
/// wraps, directly.
class WasapiPlayer {
public:
    /// sourceSampleRate: the rate `Enqueue`'s samples are produced at
    /// (e.g. WDSP's own output rate) - resampled internally to whatever
    /// rate the device's own mix format actually requires.
    /// deviceId: an AudioDeviceInfo::id from ListOutputDevices() (see
    /// audio_devices.hpp) to open that specific endpoint, or empty (the
    /// default) to keep this class's original behavior - the system
    /// default MULTIMEDIA RENDER endpoint. If a non-empty id is given but
    /// no longer resolves to a live device (unplugged since it was last
    /// selected/saved), silently falls back to the default endpoint
    /// rather than throwing - a stale saved device id must never leave
    /// this app with no audio output at all.
    /// exclusive: a known-good reference implementation's real "Exclusive
    /// Output" VAC option (VAC1_Exclusive_Out/VAC2_Exclusive_Out) - opens the device in
    /// WASAPI EXCLUSIVE mode (sole ownership, no other app can use it
    /// simultaneously) instead of the default SHARED mode. Exclusive
    /// mode requires the device's own native mix format, which shared
    /// mode's `GetMixFormat` doesn't guarantee is exclusive-compatible -
    /// if opening exclusively fails for any reason, this silently falls
    /// back to shared mode rather than throwing, same "never leave this
    /// app with no audio" posture as the stale-deviceId fallback above.
    /// sourceChannels: 1 (default, every existing caller) for a plain
    /// mono source, duplicated across every device output channel exactly
    /// as before. 2 for a genuinely independent two-channel source (added
    /// 2026-08-21 for VAC Direct I/Q - see EnqueueInterleaved's own
    /// remarks) - the two source channels map to the device's own first
    /// two output channels (L=channel 0, R=channel 1) instead of being
    /// duplicated, and a mono-only OUTPUT device falls back to channel 0
    /// only (degraded but not silent - a real device limitation, not a
    /// bug). A single instance is constructed as one or the other for its
    /// whole lifetime, matching whichever Enqueue* method its owner uses.
    /// bufferMs: the WASAPI render buffer's own duration, 2026-08-23 -
    /// a known-good reference implementation's real VAC "Buffer Size"
    /// field's own equivalent (samples-based there vs this app's own
    /// natural WASAPI time-based unit here - see this app's own VAC
    /// Buffer Size spinner remarks, settings_window.cpp, for why this
    /// exposes ms rather than faking that reference's literal
    /// sample-count scale). Default 100 matches this class's own
    /// long-standing hardcoded value (previously a NegotiateDevice-local
    /// constant) - every existing caller keeps byte-for-byte identical
    /// behavior unless it opts into a different value. Lower = less
    /// latency, higher underrun risk; higher = more robust, more latency
    /// - same real WASAPI tradeoff that reference's own Buffer Size
    /// exposes, just in the unit this app's own Initialize() call
    /// actually takes.
    explicit WasapiPlayer(
        int sourceSampleRate, const std::string& deviceId = {}, bool exclusive = false, int sourceChannels = 1,
        int bufferMs = 100);
    ~WasapiPlayer();

    WasapiPlayer(const WasapiPlayer&) = delete;
    WasapiPlayer& operator=(const WasapiPlayer&) = delete;

    /// Enqueues one batch of mono float32 samples for playback. A stalled/
    /// slow consumer drops the OLDEST buffered audio to make room, rather
    /// than growing unbounded or blocking the caller - this is a live
    /// monitor, not a recording ("discard on overflow" semantics). Only
    /// valid on an instance constructed with sourceChannels=1 (the default).
    void Enqueue(std::span<const float> monoSamples);

    /// Enqueues one batch of INTERLEAVED two-channel float32 samples
    /// (ch0, ch1, ch0, ch1, ...) - VAC Direct I/Q's own real feed (I on
    /// channel 0, Q on channel 1, or swapped - see SwapIQ's own remarks
    /// at the call site), sourced from the receiver's raw wire-rate
    /// baseband, NOT the demodulated audio Enqueue() carries. Only valid
    /// on an instance constructed with sourceChannels=2. Same overflow/
    /// discard-oldest behavior as Enqueue.
    void EnqueueInterleaved(std::span<const float> interleavedSamples);

    /// In-app output volume, 0.0-1.0 - a software gain applied to samples
    /// before they reach WASAPI, deliberately NEVER the OS/device volume.
    void SetVolume(float volume);
    [[nodiscard]] float Volume() const noexcept { return _volume.load(); }

    /// Auto RX1/RX2 stereo split, 2026-09-11 (user: "can the audio for each
    /// rx use its own speakers ie rx1 left speaker and rx2 right speaker
    /// and when just using a single rx use both left and right speakers")
    /// - only meaningful for a mono source (sourceChannels=1, every RX
    /// player); Direct I/Q's own genuinely-stereo path already maps its
    /// two source channels 1:1 to the device's first two output channels
    /// and ignores this. Both (default) is this class's original
    /// behavior - the mono sample duplicated across every device output
    /// channel. LeftOnly/RightOnly instead write the sample to ONLY
    /// device output channel 0 or 1 respectively (silence elsewhere,
    /// including any channels beyond a plain stereo pair) - see
    /// MainWindow::UpdateRxAudioChannelRouting's own remarks for when
    /// this actually gets applied (only while both RX1 and RX2 share the
    /// same physical output device). A device reporting fewer than 2
    /// output channels can't be split at all, so PullResampledInto falls
    /// back to Both there regardless of what's set here - a real device
    /// limitation, not a bug.
    /// Keeps this output in step with the audio fed to it (clock_matcher.hpp): about 80 ms is held back as a cushion and
    /// played very slightly fast or slow. Mono outputs only; ignored for Direct I/Q. Call before audio starts flowing.
    void SetClockMatching(bool on);
    /// For a source that delivers in bursts (DAB): holds back this much audio before playing, builds it up again after running
    /// dry, and keeps in step with it. Mono or stereo. Call before audio starts flowing.
    void SetCushion(double seconds);

    enum class ChannelRoute { Both, LeftOnly, RightOnly };
    void SetChannelRoute(ChannelRoute route) noexcept { _channelRoute.store(route); }
    [[nodiscard]] ChannelRoute GetChannelRoute() const noexcept { return _channelRoute.load(); }

    /// Friendly name of the device audio is actually being played to - for
    /// diagnostics/UI display.
    [[nodiscard]] const std::string& DeviceName() const noexcept { return _deviceName; }

    // Public forward declaration (definition is private to the .cpp) so
    // free helper functions there - e.g. the one-time device-negotiation
    // step - can take `Impl&` by name. Only this class's own .cpp ever
    // sees the full definition (the real WASAPI COM interface pointers),
    // so nothing meaningful actually leaks from the type NAME being
    // referenceable here - standard pimpl pattern.
    struct Impl;

private:
    void RenderThreadMain();
    [[nodiscard]] size_t PullResampledInto(float* dest, size_t framesNeeded, int channels);

    int _sourceSampleRate;
    int _sourceChannels;
    int _deviceSampleRate = 0;
    int _deviceChannels = 0;

    std::string _deviceName;

    Impl* _impl;

    std::thread _renderThread;
    std::atomic<bool> _stopping{false};

    std::mutex _bufferMutex;
    // Interleaved at _sourceChannels-per-frame (mono: just samples; stereo
    // Direct I/Q: ch0,ch1,ch0,ch1,...), at _sourceSampleRate. All indexing
    // below is in FRAMES (groups of _sourceChannels samples), not raw
    // sample count, so the existing mono path (_sourceChannels=1) is
    // completely unchanged - a frame and a sample are the same thing there.
    std::deque<float> _buffer;
    double _resamplePos = 0.0; // fractional read position into _buffer, in FRAMES, for linear resampling
    std::unique_ptr<ClockMatcher> _matcher;   // guarded by _bufferMutex; empty unless clock matching is on
    static constexpr size_t MaxBufferedFrames = 96000; // 2s at 48kHz
    // Source rate -> device rate conversion, done as audio is enqueued (WDSP polyphase FIR, one per source channel; none when the rates match), so
    // _buffer holds DEVICE-rate frames and the pull side only reads them. Guarded by _bufferMutex.
    std::vector<std::unique_ptr<hl2::freedv::Resampler>> _resamplers;
    std::vector<std::vector<float>> _resampleIn;
    std::vector<std::vector<float>> _resampleOut;
    std::vector<float> _resampled;
    void ConvertToDeviceRate(std::span<const float> interleaved);
    [[nodiscard]] size_t MaxDeviceBufferedFrames() const {
        return static_cast<size_t>(static_cast<double>(MaxBufferedFrames) * static_cast<double>(_deviceSampleRate) / static_cast<double>(_sourceSampleRate));
    }

    // Diagnostic counters (2026-09-19 audio-pitch investigation), logged by the render thread.
    std::atomic<uint64_t> _statEnqueuedFrames{0};
    std::atomic<uint64_t> _statPulledFrames{0};
    std::atomic<uint64_t> _statUnderrunCalls{0};

    std::atomic<float> _volume{1.0f};
    std::atomic<ChannelRoute> _channelRoute{ChannelRoute::Both};
};

} // namespace hl2::audio
