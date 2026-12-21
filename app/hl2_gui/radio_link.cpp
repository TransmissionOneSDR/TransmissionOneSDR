#include "radio_link.hpp"

#include <algorithm>

#include <QSettings>

#include "hl2/protocol/metis_discovery.hpp"
#include "hl2/protocol2/p2_discovery.hpp"
#include "hl2/protocol2/p2_resampler.hpp"

namespace hl2::gui {

using hl2::protocol::IqSample;

RadioLink::~RadioLink() {
    if (_p2) _p2->Stop();
}

std::unique_ptr<RadioLink> RadioLink::ForHl2(std::unique_ptr<hl2::protocol::RadioSession> session) {
    std::unique_ptr<RadioLink> link(new RadioLink());
    link->_hl2 = std::move(session);
    return link;
}

std::unique_ptr<RadioLink> RadioLink::ForStandardProtocol1(std::unique_ptr<hl2::protocol::RadioSession> session) {
    std::unique_ptr<RadioLink> link(new RadioLink());
    link->_standardP1 = true;
    session->SetStandardProtocol1ReceiveOnly(true);
    session->SetMaxReceiveFrequencyHz(61'440'000);   // the ANAN's 122.88 MHz ADC clock / 2
    link->_hl2 = std::move(session);
    return link;
}

std::unique_ptr<RadioLink> RadioLink::ForProtocol2(std::unique_ptr<hl2::protocol2::Session> session, int ddcCount, int rateKsps) {
    std::unique_ptr<RadioLink> link(new RadioLink());
    link->_p2 = std::move(session);
    link->_p2DdcCount = std::clamp(ddcCount, 1, 2);
    link->_p2RateKsps = (rateKsps == 48 || rateKsps == 96) ? rateKsps : 192;
    return link;
}

void RadioLink::SetReceiverFrequency(int receiverIndex, uint32_t hz) {
    if (_hl2) _hl2->SetReceiverFrequency(receiverIndex, hz);
    else if (_p2 && receiverIndex >= 1 && receiverIndex <= 2) _p2->SetDdcFrequencyHz(receiverIndex - 1, static_cast<double>(hz));
}
void RadioLink::SetTxFrequency(uint32_t hz) {
    if (_hl2) _hl2->SetTxFrequency(hz);
    else if (_p2) _p2->SetTxFrequencyHz(static_cast<double>(hz));
}
void RadioLink::SetMaxReceiveFrequencyHz(uint32_t hz) { if (_hl2 && !_standardP1) _hl2->SetMaxReceiveFrequencyHz(hz); }   // the HL2 ceiling does not apply to an ANAN
void RadioLink::SetGeneralConfig(int receiverCount, hl2::protocol::HermesSampleRate rate, bool rxAntennaBit, int openCollectorOutputs, bool bandVolts,
                                 bool disablePsSync, bool duplexMode) {
    if (_hl2) _hl2->SetGeneralConfig(receiverCount, rate, rxAntennaBit, openCollectorOutputs, bandVolts, disablePsSync, duplexMode);
    else if (_p2) _p2->SetOpenCollector(static_cast<uint8_t>((openCollectorOutputs & 0x7F) << 1));   // the band/filter lines ride the same setting on both radios
}
void RadioLink::SetResetOnDisconnect(bool enabled) { if (_hl2) _hl2->SetResetOnDisconnect(enabled); }
void RadioLink::SetPureSignalFeedback(bool on) { if (_hl2 && !_standardP1) _hl2->SetPureSignalFeedback(on); }
void RadioLink::SetTxLnaGain(bool enable, int gainValue) { if (_hl2 && !_standardP1) _hl2->SetTxLnaGain(enable, gainValue); }
void RadioLink::SetRxGainFullRange(int gainValue) {
    if (_hl2 && _standardP1) _hl2->SetStandardStepAttenuator(std::clamp(_gainBaseline - gainValue, 0, 31));   // the ANAN's own 0-31 dB step attenuator
    else if (_hl2) _hl2->SetRxGainFullRange(gainValue);
    else if (_p2) _p2->SetStepAttenuatorDb(0, std::clamp(_gainBaseline - gainValue, 0, 31));   // the radio's 0-31 dB step attenuator in front of the ADC
}
void RadioLink::SendI2C(int bus, bool isRead, bool stopCondition, int deviceAddress, int controlByte, int dataByte) {
    if (_hl2) _hl2->SendI2C(bus, isRead, stopCondition, deviceAddress, controlByte, dataByte);
}
void RadioLink::SetAntennaAndPaState(bool paEnabled, int driveLevel) {
    if (_hl2) _hl2->SetAntennaAndPaState(paEnabled, driveLevel);
    else if (_p2) _p2->SetDriveStep(driveLevel);
}
void RadioLink::SetTxLatencyAndPttHang(int txLatencyMs, int pttHangMs) { if (_hl2) _hl2->SetTxLatencyAndPttHang(txLatencyMs, pttHangMs); }
void RadioLink::SetCwSetup(bool enabled, int sidetoneLevel, int rfDelayMs, int hangMs, int sidetoneHz, int speedWpm, int weight) {
    if (_hl2) _hl2->SetCwSetup(enabled, sidetoneLevel, rfDelayMs, hangMs, sidetoneHz, speedWpm, weight);
}
bool RadioLink::StartTx(bool paEnabled, int driveLevel) {
    if (_hl2 && !_standardP1) _hl2->StartTx(paEnabled, driveLevel);
    else if (_p2) {
        {
            std::lock_guard lock(_p2TxMutex);
            _p2TxUp = hl2::protocol2::InterpolatingResampler(4);
        }
        _p2TxError.clear();
        return _p2->Key(driveLevel, paEnabled, &_p2TxError);
    }
    return true;
}
void RadioLink::StopTx() {
    if (_hl2) _hl2->StopTx();
    else if (_p2) _p2->Unkey();
}
void RadioLink::SendTxChunk(std::span<const uint8_t> chunk) {
    if (_hl2 && !_standardP1) _hl2->SendTxChunk(chunk);
    else if (_p2 && _p2->Keyed()) {
        std::lock_guard lock(_p2TxMutex);
        _p2TxIn.clear();
        _p2TxOut.clear();
        hl2::protocol2::AppendTxRecords(chunk, _p2TxIn);
        _p2TxUp.Process(_p2TxIn, _p2TxOut);
        _p2->SendTxIq(_p2TxOut);
    }
}

void RadioLink::StartIq() {
    if (_hl2) {
        _hl2->StartIq();
    } else if (_p2 && !_p2Started) {
        std::string error;
        _p2Started = _p2->Start(&error);
    }
}
void RadioLink::StopIq() {
    if (_hl2) _hl2->StopIq();
}
void RadioLink::StopReceiving() {
    if (_hl2) {
        _hl2->StopReceiving();
    } else if (_p2) {
        _p2->Stop();
        _p2Started = false;
    }
}

void RadioLink::StartReceiving(int receiverCount, hl2::protocol::RadioSession::MultiReceiverSamplesCallback onSamplesPerReceiver) {
    if (_hl2) {
        _hl2->StartReceiving(receiverCount, std::move(onSamplesPerReceiver));
        return;
    }
    if (!_p2) return;
    // Each DDC arrives in its own packets; hand the app aligned batches (one vector per receiver, equal length), as the HL2 does.
    struct Aligner {
        std::vector<IqSample> pending[2];
        hl2::protocol2::InterpolatingResampler up[2] = {hl2::protocol2::InterpolatingResampler(1), hl2::protocol2::InterpolatingResampler(1)};
        std::vector<hl2::protocol2::IqSampleF> scratch;
        int count = 1;
        hl2::protocol::RadioSession::MultiReceiverSamplesCallback cb;
    };
    auto aligner = std::make_shared<Aligner>();
    aligner->count = std::clamp(std::min(receiverCount, _p2DdcCount), 1, 2);
    aligner->cb = std::move(onSamplesPerReceiver);
    const int factor = 192 / _p2RateKsps;   // 4 for 48 ksps, 2 for 96 ksps, 1 for 192 ksps
    for (auto& u : aligner->up) u = hl2::protocol2::InterpolatingResampler(factor);
    _p2->SetDdcCallback([aligner](int ddc, std::span<const hl2::protocol2::IqSampleF> samples) {
        if (ddc < 0 || ddc >= aligner->count) return;
        auto& queue = aligner->pending[ddc];
        aligner->scratch.clear();
        aligner->up[ddc].Process(samples, aligner->scratch);
        for (const auto& s : aligner->scratch) queue.push_back({s.i, s.q});
        constexpr size_t kMaxPending = 192000;   // one second: if the other receiver never delivers, drop the oldest instead of growing forever
        for (auto& q : aligner->pending) {
            if (q.size() > kMaxPending) q.erase(q.begin(), q.begin() + static_cast<std::ptrdiff_t>(q.size() - kMaxPending));
        }
        size_t n = queue.size();
        if (aligner->count == 2) n = std::min(aligner->pending[0].size(), aligner->pending[1].size());
        if (n == 0) return;
        std::vector<std::vector<IqSample>> batch(static_cast<size_t>(aligner->count));
        for (int r = 0; r < aligner->count; ++r) {
            auto& q = aligner->pending[r];
            batch[static_cast<size_t>(r)].assign(q.begin(), q.begin() + static_cast<std::ptrdiff_t>(n));
            q.erase(q.begin(), q.begin() + static_cast<std::ptrdiff_t>(n));
        }
        aligner->cb(batch);
    });
    _p2->SetStatusCallback([this](const hl2::protocol2::HighPriorityStatus& status) {
        if (_p2ForwardPower) _p2ForwardPower(status.forwardPowerRaw);
        if (_p2ReflectedPower) _p2ReflectedPower(status.reversePowerRaw);
        const bool overload = (status.adcOverloadMask & 0x01) != 0;
        if (overload != _p2LastOverload) {
            _p2LastOverload = overload;
            if (_p2AdcOverload) _p2AdcOverload(overload);
        }
    });
}

void RadioLink::OnForwardPowerRawUpdated(hl2::protocol::RadioSession::ForwardPowerCallback cb) {
    if (_hl2) _hl2->OnForwardPowerRawUpdated(std::move(cb));
    else _p2ForwardPower = std::move(cb);
}
void RadioLink::OnReflectedPowerRawUpdated(hl2::protocol::RadioSession::ReflectedPowerCallback cb) {
    if (_hl2) _hl2->OnReflectedPowerRawUpdated(std::move(cb));
    else _p2ReflectedPower = std::move(cb);
}
void RadioLink::OnAdcOverloadChanged(hl2::protocol::RadioSession::AdcOverloadCallback cb) {
    if (_hl2) _hl2->OnAdcOverloadChanged(std::move(cb));
    else _p2AdcOverload = std::move(cb);
}
void RadioLink::OnHardwarePttChanged(hl2::protocol::RadioSession::HardwarePttCallback cb) { if (_hl2 && !_standardP1) _hl2->OnHardwarePttChanged(std::move(cb)); }
void RadioLink::OnI2CResponseReceived(hl2::protocol::RadioSession::I2CResponseCallback cb) { if (_hl2) _hl2->OnI2CResponseReceived(std::move(cb)); }

Protocol2Choice Protocol2Choice::FromSettings() {
    QSettings settings;
    Protocol2Choice c;
    const int type = settings.value("radio/type", 0).toInt();
    c.enabled = type == 1 || type == 3;
    c.brick2 = type == 3;
    c.txTesting = settings.value("radio/p2TxTesting", false).toBool();
    c.txDriveLimit = std::clamp(settings.value("radio/p2TxDriveLimit", 10).toInt(), 1, 100);
    c.dspClockHz = settings.value("radio/p2DspClockHz", hl2::protocol2::kDefaultDspClockHz).toDouble();
    if (c.dspClockHz < 1e6) c.dspClockHz = hl2::protocol2::kDefaultDspClockHz;
    const int rate = settings.value("radio/p2RateKsps", 192).toInt();
    c.rateKsps = (rate == 48 || rate == 96) ? rate : 192;
    c.rxAntenna = std::clamp(settings.value("radio/p2RxAntenna", 1).toInt(), 1, 3);
    if (c.brick2) {   // the Brick 2 profile: its clock is fixed
        c.dspClockHz = hl2::protocol2::kDefaultDspClockHz;
        c.rxAntenna = 1;
    }
    return c;
}

std::optional<hl2::protocol::HermesLite2Info> ConnectProtocol2(std::optional<asio::ip::address_v4> adapter, int ddcCount, const Protocol2Choice& choice,
                                                               std::unique_ptr<RadioLink>& link, std::string& error) {
    auto found = hl2::protocol2::Discovery::Broadcast(std::chrono::milliseconds(2000), adapter);
    if (found.empty() && adapter) found = hl2::protocol2::Discovery::Broadcast(std::chrono::milliseconds(2000));
    if (found.empty()) {
        error = "no Protocol 2 radio answered";
        return std::nullopt;
    }
    const auto& radio = found[static_cast<size_t>(hl2::protocol2::Discovery::PickRadio(found))];   // a TRX Duo narrow firmware answers as two radios
    hl2::protocol::HermesLite2Info info;
    info.MacAddress = radio.reply.mac;
    info.BoardId = radio.reply.boardType;
    info.FirmwareVersion = radio.reply.firmwareVersion;
    info.ReplyEndpoint = radio.endpoint;
    info.IsBusy = radio.reply.inUse;
    info.LocalAddress = radio.viaAdapter;
    for (const auto& a : hl2::protocol::MetisDiscovery::ListAdapters()) {
        if (a.Address == radio.viaAdapter) {
            info.AdapterFriendlyName = a.FriendlyName;
            info.AdapterDescription = a.Description;
            break;
        }
    }
    if (info.IsBusy) return info;   // the caller reports "in use"; no session is made

    hl2::protocol2::SessionConfig config;
    config.radioAddress = radio.endpoint.address().to_v4();
    config.radioPortBase = radio.endpoint.port();
    // Hermes-class boards (ANAN-10/10E/100) have one ADC; everything newer has two.
    config.adcCount = (choice.brick2 || radio.reply.boardType == 1 || radio.reply.boardType == 2) ? 1 : 2;
    config.profile = choice.brick2 ? hl2::protocol2::RadioProfile::Brick2 : hl2::protocol2::RadioProfile::Anan;
    config.txAllowed = choice.txTesting;
    config.txDriveLimitPercent = choice.txDriveLimit;
    const int available = radio.reply.numDdcs > 0 ? radio.reply.numDdcs : 2;
    config.ddcCount = std::clamp(std::min(ddcCount, available), 1, 2);
    config.sampleRateKsps = static_cast<uint16_t>(choice.rateKsps);   // below 192 the link interpolates up: the app's receive path works at 192 kHz
    config.dspClockHz = choice.dspClockHz;
    config.boardType = radio.reply.boardType;
    config.rxAntenna = choice.rxAntenna;
    link = RadioLink::ForProtocol2(std::make_unique<hl2::protocol2::Session>(config), config.ddcCount, choice.rateKsps);
    return info;
}

}  // namespace hl2::gui
