#include "hl2/freedv/rade_v2_decoder.hpp"

namespace hl2::freedv {

RadeV2Decoder::RadeV2Decoder(hl2::rade::RadeProtocol protocol)
    : _protocol(protocol),
      _channel(std::make_unique<hl2::rade::RadeChannel>(48000, protocol)) {
}

RadeV2Decoder::~RadeV2Decoder() = default;

void RadeV2Decoder::Process(std::span<const float> modem48k, std::vector<float>& out) {
    _channel->ProcessRx(modem48k, out);
}

void RadeV2Decoder::Reset() {
    _channel = std::make_unique<hl2::rade::RadeChannel>(48000, _protocol);
}

SyncStatus RadeV2Decoder::Status() const {
    const auto rx = _channel->RxStatus();
    return SyncStatus{rx.sync, static_cast<float>(rx.snrDb)};
}

std::string RadeV2Decoder::LastRemoteCallsign() const {
    return _channel->RxStatus().lastRemoteCallsign;
}

} // namespace hl2::freedv
