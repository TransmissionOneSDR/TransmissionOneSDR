#pragma once

#include <memory>
#include <span>
#include <string>
#include <vector>

#include "hl2/freedv/freedv_modem.hpp"
#include "hl2/rade/rade_channel.hpp"

namespace hl2::freedv {

/// RX-only wrapper around the NEW native hl2::rade::RadeChannel (2026-10,
/// see project memory's project_hl2_cpp23_rade_real_architecture_20261004.md
/// for the full research/provenance), implementing the SAME IVoiceDecoder
/// interface as the existing (older, MinGW-bridge-based) RadeDecoder in
/// rade_codec.hpp - deliberately a SEPARATE class, not a replacement of
/// that one yet, so nothing about the already-working FreeDV
/// 1600/RadeDecoder mode switch in MainWindow is touched. Not yet wired
/// into that switch - this class exists and compiles on its own, proven
/// by its own real unit test, same "isolated first, wire in later"
/// pattern RadeChannel itself was built with.
///
/// RADE V1/V2 protocol is fixed at construction (RadeChannel's own
/// requirement) - this class does not yet expose live protocol
/// switching; a caller wanting both needs two instances (or to rebuild
/// one on mode change, same constraint FreeDvRxLoop's own real
/// construction-time-only mode selection already has for FreeDV 1600
/// vs the old RadeDecoder).
class RadeV2Decoder : public IVoiceDecoder {
public:
    explicit RadeV2Decoder(hl2::rade::RadeProtocol protocol = hl2::rade::RadeProtocol::V2);
    ~RadeV2Decoder() override;
    RadeV2Decoder(const RadeV2Decoder&) = delete;
    RadeV2Decoder& operator=(const RadeV2Decoder&) = delete;
    RadeV2Decoder(RadeV2Decoder&&) = delete;
    RadeV2Decoder& operator=(RadeV2Decoder&&) = delete;

    /// Feeds 48kHz mono real modem audio; APPENDS 48kHz mono decoded
    /// speech to `out` - same bursty, caller-owned-accumulator contract
    /// as every other IVoiceDecoder (RadeChannel::ProcessRx's own
    /// contract, passed straight through).
    void Process(std::span<const float> modem48k, std::vector<float>& out) override;

    /// Rebuilds the underlying RadeChannel from scratch - RadeChannel
    /// itself has no in-place reset (its internal FIFOs/resampler/FARGAN
    /// state are cheaper to recreate than to carefully re-zero piece by
    /// piece), same tradeoff this project already made for similar
    /// stateful DSP wrappers elsewhere.
    void Reset() override;

    [[nodiscard]] SyncStatus Status() const override;

    /// The real remote callsign decoded from the last successful EOO
    /// frame (rade_text's own real LDPC decode, CRC-checked) - empty
    /// until one arrives. Not part of IVoiceDecoder's own interface
    /// (FreeDV 1600/the old RadeDecoder have no EOO equivalent), so
    /// exposed as an extra method rather than widening that interface
    /// for every decoder type.
    [[nodiscard]] std::string LastRemoteCallsign() const;

private:
    hl2::rade::RadeProtocol _protocol;
    std::unique_ptr<hl2::rade::RadeChannel> _channel;
};

} // namespace hl2::freedv
