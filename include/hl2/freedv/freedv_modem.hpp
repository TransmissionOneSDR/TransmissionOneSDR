#pragma once

#include <memory>
#include <span>
#include <vector>

namespace hl2::freedv {

/// Mode values match codec2's own FREEDV_MODE_* constants exactly - same
/// "mirror the library's C enum, don't invent app-specific values"
/// convention as hl2::wdsp::RxMode/TxMode.
enum class Mode : int { Voice1600 = 0 };   // FREEDV_MODE_1600

struct SyncStatus {
    bool synced = false;
    float snrDb = 0.0f;
};

/// Common interface both FreeDvEncoder (below) and RadeEncoder
/// (rade_codec.hpp) implement, 2026-09-15 - lets MainWindow pick which
/// concrete digital-voice mode to construct once (based on the FreeDV
/// mode combo), then drive TxDspLoop/FreeDvRxLoop's own call sites
/// unchanged regardless of which mode is actually selected. A single
/// vtable indirection per Process() call is negligible next to the real
/// DSP work inside (resampling, codec2/RADE inference).
class IVoiceEncoder {
public:
    virtual ~IVoiceEncoder() = default;
    virtual void Process(std::span<const float> speech48k, std::vector<float>& out) = 0;
    virtual void Reset() = 0;
    virtual void SetOutputGain(float linearGain) = 0;
    [[nodiscard]] virtual int ModemSampleRate() const noexcept = 0;
    [[nodiscard]] virtual int SpeechSampleRate() const noexcept = 0;
};

/// See IVoiceEncoder's own remarks - the decoder-side twin.
class IVoiceDecoder {
public:
    virtual ~IVoiceDecoder() = default;
    virtual void Process(std::span<const float> modem48k, std::vector<float>& out) = 0;
    virtual void Reset() = 0;
    [[nodiscard]] virtual SyncStatus Status() const = 0;
};

/// Encodes 48kHz mono speech into FreeDV modem audio. Separate from
/// FreeDvDecoder (not one class with a direction flag) for the same reason
/// hl2::wdsp::TxChannel is separate from RxChannel: no shared flag could
/// let an RX/TX call get mixed up at compile time, and it matters here for
/// a hard runtime reason too - each owns its own `struct freedv*` from
/// codec2, and the two are meant to live on different threads (TxDspLoop's
/// own thread here; FreeDvDecoder lives on the RX decode thread instead).
class FreeDvEncoder : public IVoiceEncoder {
public:
    explicit FreeDvEncoder(Mode mode = Mode::Voice1600);
    ~FreeDvEncoder() override;
    FreeDvEncoder(const FreeDvEncoder&) = delete;
    FreeDvEncoder& operator=(const FreeDvEncoder&) = delete;
    FreeDvEncoder(FreeDvEncoder&&) = delete;
    FreeDvEncoder& operator=(FreeDvEncoder&&) = delete;

    /// Feeds 48kHz mono speech; APPENDS 48kHz mono modem audio to `out`.
    /// Bursty by nature: emits nothing until a whole codec2 frame's worth
    /// of speech has accumulated (40ms for FreeDV 1600), then emits that
    /// frame's modem audio at once. Callers MUST NOT assume out.size()
    /// relates to in.size() on any single call.
    void Process(std::span<const float> speech48k, std::vector<float>& out) override;

    /// Flushes both resamplers and the internal FIFOs, and re-syncs the codec.
    void Reset() override;

    /// Linear output gain applied to the modem audio (default 1.0).
    void SetOutputGain(float linearGain) override;

    // Queried from codec2 at runtime, NOT hardcoded - freedv_get_*_sample_rate.
    [[nodiscard]] int ModemSampleRate() const noexcept override;
    [[nodiscard]] int SpeechSampleRate() const noexcept override;

private:
    struct Impl;
    std::unique_ptr<Impl> _impl;
};

/// Decodes FreeDV modem audio back into 48kHz mono speech. See
/// FreeDvEncoder's own remarks for why this is a separate class rather
/// than a shared one with a direction flag.
class FreeDvDecoder : public IVoiceDecoder {
public:
    explicit FreeDvDecoder(Mode mode = Mode::Voice1600);
    ~FreeDvDecoder() override;
    FreeDvDecoder(const FreeDvDecoder&) = delete;
    FreeDvDecoder& operator=(const FreeDvDecoder&) = delete;
    FreeDvDecoder(FreeDvDecoder&&) = delete;
    FreeDvDecoder& operator=(FreeDvDecoder&&) = delete;

    /// Feeds 48kHz mono modem audio; APPENDS 48kHz mono decoded speech to
    /// `out`. Same bursty contract as FreeDvEncoder::Process.
    void Process(std::span<const float> modem48k, std::vector<float>& out) override;
    void Reset() override;

    /// Snapshot of sync + SNR. Cheap. MUST be called from the same thread
    /// that calls Process() - codec2's freedv state is not thread-safe.
    /// Cross-thread consumers should read a value this class's own caller
    /// published to an atomic instead (see MainWindow's _freeDvSynced/
    /// _freeDvSnrDb once the RX decode thread lands).
    [[nodiscard]] SyncStatus Status() const override;

private:
    struct Impl;
    std::unique_ptr<Impl> _impl;
};

} // namespace hl2::freedv
