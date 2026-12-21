#pragma once

#include <memory>
#include <span>
#include <vector>

#include "hl2/freedv/freedv_modem.hpp"

namespace hl2::freedv {

/// RADE V1 (Radio Autoencoder - David Rowe's neural codec, freedv/rade_c)
/// TX/RX, same "separate encoder/decoder class, no shared direction flag"
/// shape as FreeDvEncoder/FreeDvDecoder (freedv_modem.hpp) - mirror its own
/// remarks for why. Built on the official rade_c in third_party/radae_c (the same source as RADE V2), with Opus's
/// LPCNet feature extractor in front of the encoder and its FARGAN vocoder behind the decoder, so callers only ever
/// exchange audio, never feature vectors.
///
/// Sample rate chain differs from FreeDvEncoder/FreeDvDecoder in one real
/// way: RADE's own speech-feature domain runs at 16kHz (RADE_SPEECH_
/// SAMPLE_RATE), not 8kHz like codec2's FreeDV 1600 - only the OFDM modem
/// domain (RADE_MODEM_SAMPLE_RATE) matches codec2's own 8kHz. The modem
/// domain is also natively COMPLEX IQ (RADE_COMP), not codec2's plain real
/// audio - Process()'s own `out`/`in` parameters here are real, single-
/// channel "modem audio" exactly like FreeDvEncoder/FreeDvDecoder's own
/// (ready to feed straight into this app's existing SSB TX/RX audio
/// chain), so the real<->complex conversion (and its own real, physically-
/// necessary amplitude correction - see rade_codec.cpp's own remarks)
/// happens internally, invisibly to callers.
class RadeEncoder : public IVoiceEncoder {
public:
    RadeEncoder();
    ~RadeEncoder() override;
    RadeEncoder(const RadeEncoder&) = delete;
    RadeEncoder& operator=(const RadeEncoder&) = delete;
    RadeEncoder(RadeEncoder&&) = delete;
    RadeEncoder& operator=(RadeEncoder&&) = delete;

    /// Feeds 48kHz mono speech; APPENDS 48kHz mono real modem audio to
    /// `out`. Same bursty contract as FreeDvEncoder::Process - emits
    /// nothing until a whole RADE modem frame's worth of speech (120ms)
    /// has accumulated.
    void Process(std::span<const float> speech48k, std::vector<float>& out) override;

    void Reset() override;
    void SetOutputGain(float linearGain) override;

    [[nodiscard]] int ModemSampleRate() const noexcept override;
    [[nodiscard]] int SpeechSampleRate() const noexcept override;

private:
    struct Impl;
    std::unique_ptr<Impl> _impl;
};

class RadeDecoder : public IVoiceDecoder {
public:
    RadeDecoder();
    ~RadeDecoder() override;
    RadeDecoder(const RadeDecoder&) = delete;
    RadeDecoder& operator=(const RadeDecoder&) = delete;
    RadeDecoder(RadeDecoder&&) = delete;
    RadeDecoder& operator=(RadeDecoder&&) = delete;

    /// Feeds 48kHz mono real modem audio; APPENDS 48kHz mono decoded
    /// speech to `out`. Same bursty contract as FreeDvDecoder::Process.
    void Process(std::span<const float> modem48k, std::vector<float>& out) override;
    void Reset() override;

    /// Snapshot of sync + SNR. Same single-caller-thread contract as
    /// FreeDvDecoder::Status - see its own remarks.
    [[nodiscard]] SyncStatus Status() const override;

private:
    struct Impl;
    std::unique_ptr<Impl> _impl;
};

} // namespace hl2::freedv
