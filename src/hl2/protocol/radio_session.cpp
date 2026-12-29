#include "hl2/protocol/radio_session.hpp"

#include <algorithm>
#include <exception>
#include <iostream>

#include <asio/ip/address_v4.hpp>

#include "hl2/audio/pro_audio_thread.hpp"

namespace hl2::protocol {

RadioSession::RadioSession(asio::ip::udp::endpoint radioEndpoint, HermesLite2Info radio)
    : _workGuard(asio::make_work_guard(_io)),
      _socket(_io),
      _radioEndpoint(std::move(radioEndpoint)),
      _radio(std::move(radio)),
      _keepAliveTimer(_io) {
    // Multi-radio support, Phase 8 (2026-09-22): seeded from the resolved model's own default instead of the bare
    // literal this member's own in-class initializer still carries as a fallback - see Capabilities()'s own remarks.
    // Identical value today (every descriptor but HL2's is still the same placeholder - see RadioCapabilities's own
    // defaultMaxRxFrequencyHz remarks), so this changes nothing yet; it is the correct place for a future model with
    // its own real, sourced ceiling to actually take effect without touching this constructor again.
    _maxRxFrequencyHz = Capabilities().defaultMaxRxFrequencyHz;

    asio::error_code ec;
    _socket.open(asio::ip::udp::v4(), ec);
    _socket.set_option(asio::socket_base::reuse_address(true), ec);
    // Windows' default (64 KB) is about 40 ms of IQ at 192 kHz, and the receive processing runs on the reading thread, so a
    // longer pause there lost packets. Not larger than 1 MB: what waits here is played late, and the speaker output does not catch up.
    _socket.set_option(asio::socket_base::receive_buffer_size(1024 * 1024), ec);
    // Bound to the same port MetisDiscovery uses (Metis/HPSDR Protocol 1 is
    // single-port) - discovery's own socket is already closed by the time
    // this runs. Deliberately never calls connect() on this socket:
    // a connected socket can't send to
    // an arbitrary endpoint, and every send here already specifies
    // _radioEndpoint explicitly.
    _socket.bind(asio::ip::udp::endpoint(asio::ip::address_v4::any(), MetisDiscovery::DiscoveryPort), ec);

    // An exception escaping a handler (a throwing user callback, a decode of an unexpected frame) would leave this thread and call std::terminate,
    // taking the whole program down - possibly while transmitting. Log it and keep the io loop alive instead.
    _ioThread = std::thread([this] {
        // The thread that reads the radio's packets (and runs the receive processing): the multimedia scheduler keeps a busy PC from
        // delaying it, so fewer packets are lost (performance audit finding 4, 2026-12-21). "Audio", not "Pro Audio": it does heavy work.
        const hl2::audio::ProAudioThread scheduler(L"Audio");
        while (!_stopping.load()) {
            try {
                _io.run();
                break;   // ran out of work (shutdown)
            } catch (const std::exception& e) {
                std::cerr << "[RadioSession] handler threw: " << e.what() << "\n";
            } catch (...) {
                std::cerr << "[RadioSession] handler threw an unknown exception\n";
            }
        }
    });

    // Default test config, this project's own Milestone-0
    // scope: single receiver, 48k sample rate, RX1 parked at a fixed
    // frequency until the caller changes it.
    SetGeneralConfig(1, HermesSampleRate::Rate48kHz);
    SetRx1Frequency(14'074'000); // 20m FT8 - arbitrary, known-active test frequency

    // Keep-alive starts immediately (register frames only, NOT the IQ
    // start command - see StartIq's own remarks) so the watchdog is fed
    // from the moment the session exists.
    ScheduleKeepAliveTick();
}

std::unique_ptr<RadioSession> RadioSession::Connect(const HermesLite2Info& radio) {
    return std::unique_ptr<RadioSession>(new RadioSession(radio.ReplyEndpoint, radio));
}

RadioSession::~RadioSession() {
    _stopping = true;
    try {
        _keepAliveTimer.cancel(); // this asio version only exposes the throwing overload here
    } catch (const std::exception&) {
        // Best-effort - the timer may already be inactive, which is fine.
    }
    asio::error_code ec;
    _socket.cancel(ec);
    _workGuard.reset();
    _io.stop();
    if (_ioThread.joinable()) _ioThread.join();
}

int RadioSession::ReceiveBufferBytes() const {
    asio::socket_base::receive_buffer_size size;
    asio::error_code ec;
    _socket.get_option(size, ec);
    return ec ? 0 : size.value();
}

void RadioSession::StartIq() {
    auto frame = MetisStartStopFrame::Build(MetisStartStopFrame::Streams::Iq);
    SendFrameFireAndForget(frame);
}

void RadioSession::StopIq() {
    auto frame = MetisStartStopFrame::Build(MetisStartStopFrame::Streams::None);
    SendFrameFireAndForget(frame);
}

void RadioSession::SetRegister(CommandControlFrame::Frame commandControl) {
    if (_standardP1.load()) {
        const auto adapted = CommandControlFrame::AdaptForStandardProtocol1(commandControl);
        if (!adapted) return;   // not part of the receive-only standard Protocol 1 set: never sent
        commandControl = *adapted;
    }
    SetRegisterUnfiltered(commandControl);
}

void RadioSession::SetStandardStepAttenuator(int db) {
    if (_standardP1.load()) SetRegisterUnfiltered(CommandControlFrame::SetStandardStepAttenuator(db));
}

void RadioSession::SetRegisterUnfiltered(CommandControlFrame::Frame commandControl) {
    // CommandControlFrame packs register address into byte 0 bits [7:1].
    uint8_t reg = static_cast<uint8_t>(commandControl[0] >> 1);
    // Register 0x0a also carries the PureSignal enable bit: keep it across every gain/attenuation write (it is owned by SetPureSignalFeedback).
    if (reg == 0x0a) commandControl = CommandControlFrame::WithPureSignal(commandControl, _pureSignalFeedback.load());
    // The stored (sticky) frame always keeps the receive gain; only what goes on the wire while keyed carries the PureSignal transmit gain.
    CommandControlFrame::Frame onWire = commandControl;
    // One load: the override can be cleared from another thread between a check and a second read, and WithTxGain(-1) would then clamp to gain 0 (-12 dB).
    const int txGainOverride = _txGainOverride.load();
    if (reg == 0x0a && _moxEngaged.load() && txGainOverride >= 0)
        onWire = CommandControlFrame::WithTxGain(onWire, txGainOverride);
    {
        std::lock_guard lock(_registerMutex);
        _currentRegister = reg;
        _currentRegisterValue =
            (static_cast<uint32_t>(onWire[1]) << 24) | (static_cast<uint32_t>(onWire[2]) << 16) |
            (static_cast<uint32_t>(onWire[3]) << 8) | onWire[4];
        _stickyFrames[reg] = commandControl;
    }

    auto frame = MetisEndpointFrame::Build(WithCurrentMoxBit(onWire));
    SendFrameFireAndForget(frame);
}

void RadioSession::SetRx1Frequency(uint32_t hz) { SetRegister(CommandControlFrame::SetRx1Frequency(hz)); }

void RadioSession::SetReceiverFrequency(int receiverIndex, uint32_t hz) {
    SetRegister(CommandControlFrame::SetReceiverFrequency(receiverIndex, std::min(hz, _maxRxFrequencyHz)));
}

void RadioSession::SetTxFrequency(uint32_t hz) { SetRegister(CommandControlFrame::SetTxFrequency(hz)); }

void RadioSession::SetGeneralConfig(
    int receiverCount, HermesSampleRate rate, bool rxAntennaBit, int openCollectorOutputs, bool bandVolts,
    bool disablePsSync, bool duplexMode) {
    SetRegister(CommandControlFrame::SetGeneralConfig(
        receiverCount, rate, rxAntennaBit, openCollectorOutputs, bandVolts, disablePsSync, duplexMode));
}

void RadioSession::SendI2C(int bus, bool isRead, bool stopCondition, int deviceAddress, int controlByte, int dataByte) {
    SendI2CRequest(CommandControlFrame::SetI2C(bus, isRead, stopCondition, deviceAddress, controlByte, dataByte));
}

void RadioSession::SetResetOnDisconnect(bool enabled) {
    SetRegister(CommandControlFrame::SetResetOnDisconnect(enabled));
}

void RadioSession::SetRxAttenuation(int attenuation) {
    SetRegister(CommandControlFrame::SetRxAttenuation(attenuation));
}

void RadioSession::SetRxGainFullRange(int gainValue) {
    SetRegister(CommandControlFrame::SetRxGainFullRange(gainValue));
}

void RadioSession::SetAntennaAndPaState(bool paEnabled, int driveLevel) {
    SetRegister(CommandControlFrame::SetAntennaAndPaState(paEnabled, driveLevel));
}

void RadioSession::SetTxLatencyAndPttHang(int txLatencyMs, int pttHangMs) {
    SetRegister(CommandControlFrame::SetTxLatencyAndPttHang(txLatencyMs, pttHangMs));
}

void RadioSession::SetCwSetup(bool enabled, int sidetoneLevel, int rfDelayMs, int hangMs, int sidetoneHz, int speedWpm, int weight) {
    SetRegister(CommandControlFrame::SetCwKeyer(speedWpm, weight, /*reversePaddles=*/false, /*keyerType=*/0, /*strictSpacing=*/false));
    SetRegister(CommandControlFrame::SetCwHangAndSidetone(hangMs, sidetoneHz));
    SetRegister(CommandControlFrame::SetCwEnable(enabled, sidetoneLevel, rfDelayMs));   // last: the radio acts on it only once the rest is in place
}

void RadioSession::StartTx(bool paEnabled, int driveLevel) {
    if (_standardP1.load()) return;   // standard Protocol 1 radios are receive only here
    // PA on FIRST, THEN assert mox - hardware-confirmed ordering (real
    // packet-capture verification).
    SetAntennaAndPaState(paEnabled, driveLevel);
    _moxEngaged = true;
    if (_txGainOverride.load() >= 0) ResendRegister0x0a();   // PureSignal: the keyed frame carries the transmit gain
}

void RadioSession::StopTx() {
    // Stop asserting mox FIRST, THEN disable the PA - mirror ordering.
    _moxEngaged = false;
    SetAntennaAndPaState(/*paEnabled=*/false);
    if (_txGainOverride.load() >= 0) ResendRegister0x0a();   // back to the normal receive gain
}

void RadioSession::SendTxChunk(std::span<const uint8_t> chunk1008Bytes) {
    if (_standardP1.load()) return;
    CommandControlFrame::Frame commandControl;
    {
        std::lock_guard lock(_registerMutex);
        commandControl = CommandControlFrame::Build(_currentRegister, _currentRegisterValue);
    }
    auto frame = MetisEndpointFrame::Build(WithCurrentMoxBit(commandControl), chunk1008Bytes);
    SendFrameFireAndForget(frame);
}

void RadioSession::SendI2CRequest(const CommandControlFrame::Frame& commandControl) {
    if (_standardP1.load()) return;   // I2C is a Hermes Lite 2 thing
    // Deliberately does NOT touch the sticky-register mechanism - register
    // 0x3c/0x3d is a one-shot transaction trigger, not persistent config
    // state (resending it every keep-alive would re-trigger the same I2C
    // transaction forever).
    auto frame = MetisEndpointFrame::Build(WithCurrentMoxBit(commandControl));
    SendFrameFireAndForget(frame);
}

CommandControlFrame::Frame RadioSession::WithCurrentMoxBit(CommandControlFrame::Frame commandControl) const {
    bool moxEngaged = _moxEngaged.load();
    bool currentBit = (commandControl[0] & 0x01) != 0;
    if (currentBit == moxEngaged) return commandControl;
    commandControl[0] = moxEngaged
        ? static_cast<uint8_t>(commandControl[0] | 0x01)
        : static_cast<uint8_t>(commandControl[0] & ~0x01);
    return commandControl;
}

void RadioSession::SendFrameFireAndForget(const std::vector<uint8_t>& frame) {
    // Copy into a shared_ptr so the buffer outlives this call - async_send_to
    // doesn't take ownership, and the caller's own vector may be a local
    // about to go out of scope.
    auto buffer = std::make_shared<std::vector<uint8_t>>(frame);
    _socket.async_send_to(
        asio::buffer(*buffer), _radioEndpoint,
        [buffer](const asio::error_code& ec, size_t /*bytesSent*/) {
            if (ec && ec != asio::error::operation_aborted) {
                std::cerr << "[RadioSession] send failed: " << ec.message() << "\n";
            }
        });
}

void RadioSession::ScheduleKeepAliveTick() {
    _keepAliveTimer.expires_after(std::chrono::milliseconds(KeepAliveIntervalMs));
    _keepAliveTimer.async_wait([this](const asio::error_code& ec) {
        if (ec || _stopping) return; // cancelled (shutdown) - stop rescheduling

        // REAL bug found 2026-07-26 (from a live on-air
        // packet capture): this loop's own frames carry no sample data, so
        // the radio can't tell a keep-alive frame from real TX audio -
        // sending them unconditionally spliced silence into the
        // transmitted stream every tick. Skipped entirely while MOX is
        // engaged; SenderLoop (once ported) sends real audio frames far
        // more often than this loop's own cadence requires, so the
        // watchdog stays satisfied without this loop injecting anything.
        if (!_moxEngaged.load()) {
            std::vector<CommandControlFrame::Frame> frames;
            {
                std::lock_guard lock(_registerMutex);
                frames.reserve(_stickyFrames.size());
                for (auto& [reg, frame] : _stickyFrames) frames.push_back(frame);
            }
            for (auto& commandControl : frames) {
                auto frame = MetisEndpointFrame::Build(WithCurrentMoxBit(commandControl));
                SendFrameFireAndForget(frame);
            }
        }

        ScheduleKeepAliveTick();
    });
}

void RadioSession::StartReceiving(SamplesCallback onSamples) {
    _onSamples = std::move(onSamples);
    _onSamplesPerReceiver = nullptr;
    _multiReceiverCount = 0; // 0 = single-receiver Decode()
    _sequence.Reset();   // the radio numbers a new stream afresh
    _receiving = true;
    _receiveLoopActive = true;
    ReceiveOnce();
}

void RadioSession::StartReceiving(int receiverCount, MultiReceiverSamplesCallback onSamplesPerReceiver) {
    _onSamplesPerReceiver = std::move(onSamplesPerReceiver);
    _onSamples = nullptr;
    _multiReceiverCount = receiverCount;
    _sequence.Reset();   // the radio numbers a new stream afresh
    _receiving = true;
    _receiveLoopActive = true;
    ReceiveOnce();
}

void RadioSession::StopReceiving() {
    // REAL bug caught before this ever shipped:
    // an earlier version of this just set _receiving=false and returned
    // immediately, relying on the CURRENTLY-pending async_receive_from to
    // complete on its own before that flag was ever checked - but nothing
    // completes a receive with no data coming (the loopback-socket test
    // scenario, and genuinely possible on real hardware between packets
    // too), so the loop would never actually stop, and "StopReceiving()
    // then immediately StartReceiving() again" (a live receiver-count
    // change) could leave TWO outstanding async_receive_from calls on the
    // same socket. Fixed by genuinely CANCELING the pending operation and
    // blocking the calling thread until the io-thread-side loop confirms
    // it stopped.
    _receiving = false;
    asio::error_code ec;
    _socket.cancel(ec);

    // Bounded wait (5s - "stops without hanging") - polling rather than a condition variable
    // for simplicity; fine for an operation that should complete in
    // microseconds once cancel() lands on the io thread.
    for (int i = 0; i < 500 && _receiveLoopActive.load(); i++) {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
}

void RadioSession::ReceiveOnce() {
    // The sender goes into its own endpoint, NOT _radioEndpoint: asio overwrites that argument with every datagram's sender, so any other host
    // sending to port 1024 (another HPSDR program doing a discovery broadcast, a second copy on another PC) used to redirect every later command and
    // keep-alive to that host and leave the radio with no one to talk to (code review 2026-10-13). Datagrams from anyone but the radio's address are
    // ignored.
    _socket.async_receive_from(
        asio::buffer(_recvBuffer), _receiveFrom,
        [this](const asio::error_code& ec, size_t bytesReceived) {
            // Windows reports an ICMP "port unreachable" from an earlier send (radio switched off, rebooting) as connection_reset on the NEXT
            // receive, and an oversize foreign datagram as message_size. Neither means the socket is unusable: ending the loop here used to leave
            // the program deaf to the radio for good, even after it came back. Only a real stop (cancel/close) ends the loop.
            const bool transient = ec == asio::error::connection_reset || ec == asio::error::connection_refused ||
                                   ec == asio::error::message_size || ec == asio::error::host_unreachable ||
                                   ec == asio::error::network_unreachable;
            if ((ec && !transient) || _stopping || !_receiving) {
                _receiveLoopActive = false;
                return;
            }
            if (!ec && _receiveFrom.address() == _radioEndpoint.address()) {
                try {
                    DispatchIncomingFrame(std::span<const uint8_t>(_recvBuffer.data(), bytesReceived));
                } catch (const std::exception& e) {
                    std::cerr << "[RadioSession] frame handler threw: " << e.what() << "\n";
                } catch (...) {
                    std::cerr << "[RadioSession] frame handler threw an unknown exception\n";
                }
            }
            ReceiveOnce();
        });
}

void RadioSession::DispatchIncomingFrame(std::span<const uint8_t> buffer) {
    if (!IqPacketParser::LooksLikeValidFrame(buffer)) return;
    if (const auto number = IqPacketParser::TryDecodeIqSequence(buffer)) _lostPackets.fetch_add(_sequence.Add(*number));

    if (_multiReceiverCount == 0) {
        if (_onSamples) {
            auto samples = IqPacketParser::Decode(buffer);
            if (!samples.empty()) _onSamples(samples);
        }
    } else {
        if (_onSamplesPerReceiver) {
            auto perReceiver = IqPacketParser::DecodeMultiReceiver(buffer, _multiReceiverCount);
            if (!perReceiver.empty() && !perReceiver[0].empty()) _onSamplesPerReceiver(perReceiver);
        }
    }

    if (_onForwardPower) {
        if (auto fwdPower = IqPacketParser::TryDecodeForwardPowerRaw(buffer)) _onForwardPower(*fwdPower);
    }
    if (_onReflectedPower) {
        if (auto refPower = IqPacketParser::TryDecodeReflectedPowerRaw(buffer)) _onReflectedPower(*refPower);
    }
    if (_onI2CResponse) {
        if (auto i2c = IqPacketParser::TryDecodeI2CResponse(buffer)) _onI2CResponse(*i2c);
    }
    if (_onAdcOverload) {
        if (auto overloaded = IqPacketParser::TryDecodeAdcOverload(buffer)) _onAdcOverload(*overloaded);
    }
    if (_onHardwarePtt) {
        if (auto hwPtt = IqPacketParser::TryDecodeHardwarePtt(buffer)) _onHardwarePtt(*hwPtt);
    }
}

} // namespace hl2::protocol

namespace hl2::protocol {

void RadioSession::SetPureSignalFeedback(bool on) {
    _pureSignalFeedback.store(on);
    CommandControlFrame::Frame base = CommandControlFrame::SetRxAttenuation(0);   // used only if no register 0x0a was ever written
    {
        std::lock_guard lock(_registerMutex);
        const auto it = _stickyFrames.find(0x0a);
        if (it != _stickyFrames.end()) base = it->second;
    }
    SetRegister(CommandControlFrame::WithPureSignal(base, on));
}

} // namespace hl2::protocol

namespace hl2::protocol {

void RadioSession::ResendRegister0x0a() {
    CommandControlFrame::Frame base = CommandControlFrame::SetRxAttenuation(0);   // only if no register 0x0a was ever written
    {
        std::lock_guard lock(_registerMutex);
        const auto it = _stickyFrames.find(0x0a);
        if (it != _stickyFrames.end()) base = it->second;
    }
    SetRegister(base);
}

void RadioSession::SetTxLnaGain(bool enable, int gainValue) {
    if (_standardP1.load()) return;
    _txGainOverride.store(enable ? std::clamp(gainValue, 0, 60) : -1);
    ResendRegister0x0a();   // applies the new value now if keyed; otherwise just re-sends the receive gain unchanged
}

} // namespace hl2::protocol
