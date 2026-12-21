#pragma once

#include <memory>
#include <span>
#include <string>
#include <vector>

// RadeChannel - a real-time-safe C++ wrapper around the full RADE V1/V2
// digital-voice pipeline (radae_c modem + opus_dnn's LPCNet feature
// extractor/FARGAN vocoder + r8brain resampling + radae_micdsp's
// RNNoise/AGC/EQ mic conditioning + rade_text's EOO callsign codec).
//
// The staging, FIFO order, and every numeric constant here (RADE_TX_SCALE_*,
// the real/imaginary-discard convention, the EOO silence-hold handshake) are
// copied from sv1eia/Thetis-RADE's own real, working implementation
// (Source/ChannelMaster/radae.c), not invented - see project memory's
// project_hl2_cpp23_rade_real_architecture_20261004.md for the full
// research trail and WHY each stage exists in this order. This class is
// the first real C++ port of that architecture, built and unit-tested in
// isolation (tests/rade/rade_channel_tests.cpp) - it is NOT yet wired into
// hl2_gui's own TX/RX audio chains or any GUI. That wiring is deliberately
// a separate, later step: this class's job is to prove the pipeline
// composes correctly as reusable, testable code before anything touches
// live audio devices or the transmitter.
//
// Unlike TxChannel/RxChannel (which process raw WDSP channels), RadeChannel
// operates entirely at the APPLICATION's own audio rate (whatever sampleRate
// is passed at construction, e.g. 48000 - matches "outrate" in the real
// architecture) on BOTH sides - callers never see the 8kHz modem rate or
// the 16kHz speech rate internally; those conversions happen inside.
//
//   TX: real mic audio in (sampleRate) -> RNNoise/AGC/EQ -> 16kHz ->
//       LPCNet features -> RADE encode -> RADE_TX_SCALE_* -> 8kHz modem ->
//       sampleRate -> audio out, ready to inject exactly where this app's
//       own Translated Transmit/Voice Keyer already replace the mic
//       (txSource in the mic-capture callback, main_window.cpp).
//   RX: real demodulated audio in (sampleRate, from WDSP's own RX chain
//       output) -> sampleRate -> 8kHz modem -> RADE decode -> FARGAN
//       synthesis -> 16kHz -> sampleRate -> speech audio out, ready to
//       play back exactly where this app's own RX audio output already goes.
namespace hl2::rade {

enum class RadeProtocol { V1, V2 };

/// Live meter/status readout - mirrors the real architecture's own
/// per-block sync/SNR/level/clip tracking (radae.c's g_radae_sync,
/// g_radae_snr_db, g_rx_in_level_dbfs_q, etc.), read after each ProcessRx
/// call.
struct RadeRxStatus {
    bool sync = false;
    int snrDb = 0;
    float rxLevelDbfs = -120.0f;
    bool clip = false;
    /// Empty until an EOO frame from the remote station has been
    /// successfully decoded (CRC-checked) via rade_text.
    std::string lastRemoteCallsign;
};

/// TX-side meter readout, read after each ProcessTx call.
struct RadeTxStatus {
    float micLevelDbfs = -120.0f;
    bool micClip = false;
};

class RadeChannel {
public:
    /// sampleRate: this app's own real TX/RX audio rate (e.g. 48000) -
    /// the SAME rate TxChannel/RxChannel already operate at, so this
    /// class's input/output slots straight into those existing call
    /// sites with no extra resampling at the boundary.
    RadeChannel(int sampleRate, RadeProtocol protocol);
    ~RadeChannel();

    RadeChannel(const RadeChannel&) = delete;
    RadeChannel& operator=(const RadeChannel&) = delete;
    RadeChannel(RadeChannel&&) = delete;
    RadeChannel& operator=(RadeChannel&&) = delete;

    /// Runs real mic audio through the full TX pipeline (mic-conditioning
    /// -> LPCNet -> RADE encode -> modem-scale -> resample). Appends
    /// whatever modem-rate-derived audio is ready THIS call into `out`
    /// (does NOT clear `out` first - same "caller-owned accumulator"
    /// shape as this app's own FIFO-draining patterns elsewhere) - the
    /// real pipeline has multi-stage latency (RNNoise's own ~10ms frame,
    /// the two resampler stages, LPCNet's 10ms analysis frame), so a
    /// single call's worth of input does NOT produce a same-sized burst
    /// of output; some calls may append nothing at all, matching
    /// `radae_micdsp_process`'s own documented "may return 0 during
    /// startup priming" behavior. Real target output level: the real
    /// measured RADE_TX_SCALE_V1 (0.5, ~-6dBFS) / RADE_TX_SCALE_V2 (0.66) -
    /// see this class's own .cpp for the exact constants.
    void ProcessTx(std::span<const float> micIn, std::vector<float>& out);

    /// Runs real demodulated audio through the full RX pipeline
    /// (resample -> RADE decode -> FARGAN synthesis -> resample).
    /// Appends decoded speech audio to `out` (same accumulator shape as
    /// ProcessTx) - again NOT 1:1 with input length. Updates the status
    /// returned by RxStatus() as a side effect (sync/SNR tracked every
    /// internal RADE decode call, same cadence as the real architecture).
    void ProcessRx(std::span<const float> audioIn, std::vector<float>& out);

    /// Schedules a double-EOO burst (this station's own callsign, LDPC-
    /// encoded via rade_text to the real on-air FreeDV-GUI wire format)
    /// into the TX pipeline. Call this ONCE when the operator releases
    /// PTT, BEFORE actually unkeying the radio - then keep calling
    /// ProcessTx with silence (or simply stop feeding real mic audio)
    /// and poll EooFlushed() each call; only unkey once it returns true.
    /// This mirrors the real architecture's own "PTTRADE arbiter"
    /// silence-hold handshake exactly - skipping it means the remote
    /// station never hears your callsign, because the EOO frame gets cut
    /// off mid-transmission by an immediate unkey.
    void RequestEndOfOver(const std::string& callsign);

    /// True once a previously-requested EOO has fully drained out of
    /// ProcessTx's output (both repeats plus the trailing silence) - see
    /// RequestEndOfOver's own remarks for the required unkey sequencing.
    /// Always true when no EOO is pending.
    [[nodiscard]] bool EooFlushed() const noexcept;

    [[nodiscard]] RadeProtocol Protocol() const noexcept { return _protocol; }
    [[nodiscard]] RadeRxStatus RxStatus() const noexcept { return _rxStatus; }
    [[nodiscard]] RadeTxStatus TxStatus() const noexcept { return _txStatus; }

    /// "RADE Mic level" - the one TX-side gain knob the real architecture
    /// keeps independent of this app's own normal Mic Gain (which should
    /// be held at a fixed/neutral setting while RADE TX is active, same
    /// reasoning as ApplySynthesizedVoiceInputGain's own remarks in
    /// main_window.cpp for Translated Transmit/Voice Keyer). Linear gain
    /// applied to the raw mic signal before RNNoise/AGC/EQ ever see it.
    void SetMicGainLinear(double gain);

    /// RNNoise denoiser enable - first stage of the mic-conditioning chain.
    void SetMicRNNoiseEnabled(bool enabled);
    /// ITU-R BS.1770 K-weighted AGC enable + target loudness (LUFS,
    /// typically -30..-15, FreeDV-GUI's own default -23).
    void SetMicAgcEnabled(bool enabled);
    void SetMicAgcTargetLufs(double lufs);
    /// 3-band biquad EQ enable + per-band parameters - last mic-chain
    /// stage before LPCNet feature extraction.
    void SetMicEqEnabled(bool enabled);
    void SetMicEqBass(double freqHz, double gainDb);
    void SetMicEqMid(double freqHz, double gainDb, double q);
    void SetMicEqTreble(double freqHz, double gainDb);
    void SetMicEqVolume(double gainDb);

private:
    struct Impl;
    std::unique_ptr<Impl> _impl;

    int _sampleRate;
    RadeProtocol _protocol;
    RadeRxStatus _rxStatus;
    RadeTxStatus _txStatus;
};

} // namespace hl2::rade
