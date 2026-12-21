#pragma once

#include "command_control_frame.hpp"
#include "iq_packet_parser.hpp"
#include "metis_discovery.hpp"
#include "metis_frames.hpp"
#include "radio_model.hpp"
#include "sequence_tracker.hpp"

#include <array>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <thread>
#include <vector>

#include <asio/io_context.hpp>
#include <asio/executor_work_guard.hpp>
#include <asio/steady_timer.hpp>

// See this file's own
// extensive remarks for the full hardware-verification history behind
// every ordering rule and bug fix here (sticky registers, mox-bit
// normalization, the StartIq-after-StartReceiving ordering, the TX
// keep-alive-silence-splicing bug). This class owns its own io_context on
// a dedicated background thread - every
// event fires off the network thread, subscriber's job to marshal to a UI
// thread if needed, since no wider app threading model exists
// yet (see docs/architecture.md).
namespace hl2::protocol {

class RadioSession {
public:
    static constexpr int KeepAliveIntervalMs = 100;

    using SamplesCallback = std::function<void(const std::vector<IqSample>&)>;
    using MultiReceiverSamplesCallback = std::function<void(const std::vector<std::vector<IqSample>>&)>;
    using ForwardPowerCallback = std::function<void(int)>;
    /// HL2-native reflected power raw ADC count - RADDR=0x02/AIN2, see
    /// IqPacketParser::TryDecodeReflectedPowerRaw's own remarks. Added
    /// 2026-08-31 alongside ForwardPowerCallback's own long-standing
    /// pattern, wired the same way (see OnBufferReceived's own .cpp).
    using ReflectedPowerCallback = std::function<void(int)>;
    using AdcOverloadCallback = std::function<void(bool)>;
    using HardwarePttCallback = std::function<void(bool)>;
    using I2CResponseCallback = std::function<void(std::array<uint8_t, 4>)>;

    /// Binds a socket to MetisDiscovery::DiscoveryPort and starts the
    /// keep-alive loop immediately (register frames only, NOT the IQ start
    /// command - see StartIq's own remarks on why that's a deliberately
    /// separate step). Defaults to single-receiver/48kHz/RX1 @ 14.074MHz,
    /// this project's own Milestone-0-scoped defaults.
    [[nodiscard]] static std::unique_ptr<RadioSession> Connect(const HermesLite2Info& radio);

    ~RadioSession();

    /// IQ packets that never arrived, counted from the gaps in the radio's packet numbers since this session connected.
    [[nodiscard]] std::uint64_t LostPackets() const noexcept { return _lostPackets.load(); }
    /// The socket's receive buffer as Windows reports it.
    [[nodiscard]] int ReceiveBufferBytes() const;

    RadioSession(const RadioSession&) = delete;
    RadioSession& operator=(const RadioSession&) = delete;

    [[nodiscard]] const HermesLite2Info& Radio() const noexcept { return _radio; }
    /// Multi-radio support, Phase 1 (2026-09-22): the capability descriptor for whichever radio this session
    /// connected to, resolved from its discovered board id. Currently always resolves to kHermesLite2Capabilities -
    /// see CapabilitiesForBoardId's own remarks for why that is honest today, not a bug. Nothing in this class reads
    /// from it yet (RadioSession's own constants - _maxRxFrequencyHz's default, etc. - are still set independently);
    /// this exists so callers can start keying UI/logic off "what radio is this" ahead of that rewiring.
    [[nodiscard]] const RadioCapabilities& Capabilities() const noexcept {
        return CapabilitiesForBoardId(static_cast<RadioBoardId>(_radio.BoardId));
    }

    /// Tells the radio to start sending IQ data - deliberately separate
    /// from Connect(). Call StartReceiving() FIRST, then this - avoids a
    /// real backlog/buffer-overrun bug when the ordering is reversed.
    void StartIq();
    /// Mirror of StartIq - call this BEFORE StopReceiving() for a live
    /// receiver-count change, same ordering discipline in reverse.
    void StopIq();

    void SetRx1Frequency(uint32_t hz);
    void SetReceiverFrequency(int receiverIndex, uint32_t hz);
    void SetTxFrequency(uint32_t hz);
    /// Ceiling every SetReceiverFrequency() call is clamped to before it
    /// reaches the wire - default 38.4MHz, the real stock Hermes Lite 2
    /// receive ceiling (a known-good reference implementation's own H/W
    /// Select tab exposes the same value as "MaxRXFreq", user-editable
    /// per-radio; this app mirrors that via
    /// MainWindow's HL2 Options tab). Single choke point rather than a
    /// per-call-site check - every RX1/RX2 tuning path in this app already
    /// funnels through SetReceiverFrequency, so this protects all of them
    /// (band select, click-to-tune, VFO sync, RIT restore, TCI, MIDI,
    /// DX cluster) without touching each one individually.
    void SetMaxReceiveFrequencyHz(uint32_t hz) { _maxRxFrequencyHz = hz; }
    /// The ceiling currently in effect - seeded from the connected radio's own resolved RadioCapabilities at
    /// construction (Phase 8, 2026-09-22), then whatever SetMaxReceiveFrequencyHz was last called with, if ever.
    [[nodiscard]] uint32_t MaxReceiveFrequencyHz() const noexcept { return _maxRxFrequencyHz; }
    void SetGeneralConfig(
        int receiverCount, HermesSampleRate rate, bool rxAntennaBit = false,
        int openCollectorOutputs = 0, bool bandVolts = false, bool disablePsSync = false,
        bool duplexMode = false);
    void SetResetOnDisconnect(bool enabled);
    void SetRxAttenuation(int attenuation);
    void SetRxGainFullRange(int gainValue);
    /// Sets or clears the PureSignal enable bit (register 0x0a bit 22) keeping the LNA bits as last written. Added 2026-11-07 for the listen-only
    /// feedback check; any later SetRxAttenuation/SetRxGainFullRange write replaces register 0x0a and so clears the bit again (the safe default).
    void SetPureSignalFeedback(bool on);
    /// PureSignal transmit-time LNA gain, sent the way Thetis/Lyra do on an HL2: while keyed, the register 0x0a frame carries `gainValue` (0-60, as
    /// SetRxGainFullRange); at key-up the normal receive gain is sent again. `enable` false removes the override. Takes effect at once if keyed.
    void SetTxLnaGain(bool enable, int gainValue);
    [[nodiscard]] bool Transmitting() const noexcept { return _moxEngaged.load(); }
private:
    std::atomic<bool> _pureSignalFeedback{false};   // owned here so a later register 0x0a write (gain/attenuation) cannot silently clear the bit
    std::atomic<int> _txGainOverride{-1};           // transmit-time gain for register 0x0a, -1 = none
    void ResendRegister0x0a();                       // re-sends the stored 0x0a frame (with the override if keyed)
public:
    /// Standard Protocol 1 radio (Apache Labs ANAN), receive only: filters every register frame through
    /// CommandControlFrame::AdaptForStandardProtocol1 so nothing Hermes-Lite-specific or transmit-related reaches the radio.
    void SetStandardProtocol1ReceiveOnly(bool on) { _standardP1 = on; }
    /// The ANAN's own 0-31 dB step attenuator (only meaningful in standard Protocol 1 mode).
    void SetStandardStepAttenuator(int db);
    /// One-shot HL2 IO Board I2C transaction request - see
    /// CommandControlFrame::SetI2C's own header remarks for the full real
    /// register format/device addresses. bus: 1 or 2. isRead: false=write
    /// (dataByte is sent), true=read (dataByte is typically 0, the actual
    /// read result arrives later via OnI2CResponseReceived).
    void SendI2C(int bus, bool isRead, bool stopCondition, int deviceAddress, int controlByte, int dataByte);
    /// The ONLY correct way to change PA/antenna-routing state - see
    /// CommandControlFrame::SetAntennaAndPaState's own remarks for the
    /// composability hazard (sticky-register-overwrite) this avoids by
    /// combining both bits in one write. Deliberately no separate
    /// SetAntennaAlwaysRx/SetPaEnable exposed here - those are only for
    /// isolated bit-assertion tests, never live code.
    void SetAntennaAndPaState(bool paEnabled, int driveLevel = 0);
    void SetTxLatencyAndPttHang(int txLatencyMs, int pttHangMs);
    /// CW transmit set-up (see CommandControlFrame::SetCwEnable / SetCwHangAndSidetone / SetCwKeyer). Enable only while sending.
    void SetCwSetup(bool enabled, int sidetoneLevel, int rfDelayMs, int hangMs, int sidetoneHz, int speedWpm, int weight);

    /// Enables the PA then asserts mox on every subsequent outgoing frame -
    /// hardware-confirmed ordering.
    /// paEnabled=false is a dry-run (full TX chain runs, no RF leaves the
    /// radio) - defaults true.
    void StartTx(bool paEnabled = true, int driveLevel = 0);
    /// Stops asserting mox FIRST, then disables the PA - mirror ordering of StartTx.
    void StopTx();
    /// Sends one 1008-byte TX I/Q chunk (see TxFrameSender - not yet
    /// ported), piggybacking the most recently set sticky register.
    void SendTxChunk(std::span<const uint8_t> chunk1008Bytes);
    /// One-shot HL2 IO Board I2C request - deliberately NOT sticky (a
    /// one-shot transaction trigger, not persistent config state).
    void SendI2CRequest(const CommandControlFrame::Frame& commandControl);

    /// Starts receiving IQ frames and invoking onSamples for each decoded
    /// batch, until StopReceiving() or destruction. Callback fires on this
    /// session's own background thread.
    void StartReceiving(SamplesCallback onSamples);
    /// Multi-receiver counterpart - see IqPacketParser::DecodeMultiReceiver.
    void StartReceiving(int receiverCount, MultiReceiverSamplesCallback onSamplesPerReceiver);
    /// Stops the current receive loop (whichever StartReceiving overload
    /// started it) without touching the rest of the session - e.g. for a
    /// live receiver-count change (stop, then StartReceiving again with
    /// the new count).
    void StopReceiving();

    /// All four fire on this session's own background thread, same
    /// convention as the samples callback - see each event's own
    /// remarks below for what it means.
    void OnForwardPowerRawUpdated(ForwardPowerCallback cb) { _onForwardPower = std::move(cb); }
    void OnReflectedPowerRawUpdated(ReflectedPowerCallback cb) { _onReflectedPower = std::move(cb); }
    void OnAdcOverloadChanged(AdcOverloadCallback cb) { _onAdcOverload = std::move(cb); }
    void OnHardwarePttChanged(HardwarePttCallback cb) { _onHardwarePtt = std::move(cb); }
    void OnI2CResponseReceived(I2CResponseCallback cb) { _onI2CResponse = std::move(cb); }

private:
    RadioSession(asio::ip::udp::endpoint radioEndpoint, HermesLite2Info radio);

    void SetRegister(CommandControlFrame::Frame commandControl);
    void SetRegisterUnfiltered(CommandControlFrame::Frame commandControl);
    std::atomic<bool> _standardP1{false};
    [[nodiscard]] CommandControlFrame::Frame WithCurrentMoxBit(CommandControlFrame::Frame commandControl) const;
    void SendFrameFireAndForget(const std::vector<uint8_t>& frame);
    void ScheduleKeepAliveTick();
    void DispatchIncomingFrame(std::span<const uint8_t> buffer);
    void ReceiveOnce();

    asio::io_context _io;
    asio::executor_work_guard<asio::io_context::executor_type> _workGuard;
    std::thread _ioThread;

    asio::ip::udp::socket _socket;
    asio::ip::udp::endpoint _radioEndpoint;
    asio::ip::udp::endpoint _receiveFrom;   // who the datagram being received came from (kept apart from _radioEndpoint on purpose, see ReceiveOnce)
    HermesLite2Info _radio;

    asio::steady_timer _keepAliveTimer;
    std::atomic<bool> _stopping{false};

    std::mutex _registerMutex;
    uint8_t _currentRegister = 0x02;
    uint32_t _currentRegisterValue = 0;
    uint32_t _maxRxFrequencyHz = 38'400'000;
    std::map<uint8_t, CommandControlFrame::Frame> _stickyFrames;

    std::atomic<bool> _moxEngaged{false};
    std::atomic<bool> _receiving{false};
    std::atomic<bool> _receiveLoopActive{false};
    int _multiReceiverCount = 1; // 0 = single-receiver Decode(), >=1 = DecodeMultiReceiver
    SamplesCallback _onSamples;
    MultiReceiverSamplesCallback _onSamplesPerReceiver;

    std::array<uint8_t, IqPacketParser::FrameLength> _recvBuffer{};
    SequenceTracker _sequence;   // receive thread only; restarted while no receive loop is running
    std::atomic<std::uint64_t> _lostPackets{0};

    ForwardPowerCallback _onForwardPower;
    ReflectedPowerCallback _onReflectedPower;
    AdcOverloadCallback _onAdcOverload;
    HardwarePttCallback _onHardwarePtt;
    I2CResponseCallback _onI2CResponse;
};

} // namespace hl2::protocol
