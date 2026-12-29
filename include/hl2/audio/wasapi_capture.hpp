#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <thread>
#include <vector>

// Native Windows Core Audio COM interfaces, same
// approach as WasapiPlayer (see that
// header's own remarks) - IAudioCaptureClient is WasapiPlayer's mirror
// image, not a different library.
//
// Deliberate design choice: this uses WASAPI's EVENT-SYNC mode (matches WasapiPlayer's own
// already-proven, hardware-verified pattern in this project), not
// polling mode. An earlier attempt at event-sync capture
// (2026-07-26), hit a "bubbly" audio symptom, and reverted to polling -
// but that was BEFORE the real root cause of a related, once-live TX
// audio "wobble" complaint was found (2026-08-01): WdspTxChannel was
// discarding whole buffers on WDSP's normal fexchange2 error -2 (see
// TxChannel::Process's own remarks). It's plausible the 2026-07-26
// "bubbly" symptom was actually the SAME underlying discard bug wearing
// a different mask, not a genuine problem with event-sync capture itself
// - not proven, just a real possibility worth recording here. Since this
// project's TxChannel already carries the real fix forward from day one,
// starting with the architecturally simpler/lower-latency event-sync
// mode (rather than pre-emptively avoiding it for a reason that may not
// even apply here) is a deliberate, informed choice - revisit if a
// similar symptom ever shows up here too.
namespace hl2::audio {

/// Captures a continuous stream of mono float32 audio from the current
/// Windows default communications capture endpoint via WASAPI shared
/// mode, resamples it to `targetSampleRate`, and delivers it in
/// exact-`chunkSize` batches via `callback` (WDSP buffer-size batches).
class WasapiCapture {
public:
    using Callback = std::function<void(std::span<const float> monoSamples)>;

    /// targetSampleRate: the rate delivered chunks are resampled TO
    /// (e.g. the TX channel's own sample rate) - the device's actual
    /// native mix format rate is independently negotiated and may
    /// differ. chunkSize: exact sample count per callback invocation.
    /// callback fires on this class's own dedicated capture thread, NOT
    /// the constructing thread - callers must marshal onward themselves
    /// if needed (matches WasapiPlayer's own render-thread convention).
    /// deviceId: an AudioDeviceInfo::id from ListInputDevices() (see
    /// audio_devices.hpp) to open that specific endpoint, or empty (the
    /// default) to keep this class's original behavior - see
    /// WasapiPlayer's own deviceId remarks for the stale-id fallback
    /// behavior, which is identical here. exclusive: see WasapiPlayer's
    /// own exclusive remarks - identical semantics/fallback here.
    /// bufferMs: see WasapiPlayer's own identical parameter remarks
    /// (real reference-implementation VAC Buffer Size equivalent) - default 100 preserves
    /// every existing caller's behavior unchanged.
    WasapiCapture(
        int targetSampleRate, size_t chunkSize, Callback callback, const std::string& deviceId = {},
#ifdef _WIN32
        bool exclusive = false, int bufferMs = 100);
#else
        bool exclusive = false, int bufferMs = 20);   // PortAudio waits for the whole of it
#endif
    ~WasapiCapture();

    WasapiCapture(const WasapiCapture&) = delete;
    WasapiCapture& operator=(const WasapiCapture&) = delete;

    /// Friendly name of the device audio is actually being captured
    /// from - for diagnostics/UI display.
    [[nodiscard]] const std::string& DeviceName() const noexcept { return _deviceName; }

    // Public forward declaration (definition is private to the .cpp) -
    // same pimpl pattern as WasapiPlayer::Impl, see its own remarks.
    struct Impl;

private:
    void CaptureThreadMain();

    int _targetSampleRate;
    size_t _chunkSize;
    Callback _callback;

    int _deviceSampleRate = 0;
    int _deviceChannels = 0;
    std::string _deviceName;

    Impl* _impl;

    std::thread _captureThread;
    std::atomic<bool> _stopping{false};

    // Resampling state (device rate -> targetSampleRate) and the
    // post-resample mono queue awaiting chunking - both only ever
    // touched from CaptureThreadMain, no locking needed (unlike
    // WasapiPlayer's cross-thread Enqueue/Pull, there's only one
    // producer AND consumer here: this class's own capture thread).
    double _resamplePos = 0.0;
    std::vector<float> _pending;
};

} // namespace hl2::audio
