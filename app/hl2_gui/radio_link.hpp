#pragma once

#include <array>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "hl2/protocol/radio_session.hpp"
#include "hl2/protocol2/p2_resampler.hpp"
#include "hl2/protocol2/p2_session.hpp"

// The one thing MainWindow talks to as "the radio" (2026-10-22). For the Hermes Lite 2 it forwards every call,
// unchanged, to the existing RadioSession (so that path behaves exactly as before). For a Protocol 2 radio
// (Apache Labs ANAN family, Brick 2, TRX Duo) it drives hl2::protocol2::Session instead: tuning goes to the
// DDC frequency, receiver samples are handed to the same callback shape the HL2 uses, and everything that is
// Hermes-Lite-specific (I2C, CW keyer, general config...) does nothing. Transmit on a Protocol 2 radio is a
// TESTING choice (2026-12-03): the session sends PTT, drive and transmit I/Q only when the operator allowed it.
namespace hl2::gui {

class RadioLink {
public:
    static std::unique_ptr<RadioLink> ForHl2(std::unique_ptr<hl2::protocol::RadioSession> session);
    /// A standard Protocol 1 ANAN (Hermes / Angelia / Orion board ids): the Hermes Lite 2 session class, but with every register frame filtered
    /// down to the receive-only set (see CommandControlFrame::AdaptForStandardProtocol1) and no transmit of any kind.
    static std::unique_ptr<RadioLink> ForStandardProtocol1(std::unique_ptr<hl2::protocol::RadioSession> session);
    static std::unique_ptr<RadioLink> ForProtocol2(std::unique_ptr<hl2::protocol2::Session> session, int ddcCount, int rateKsps = 192);

    ~RadioLink();   // stops a Protocol 2 session first: its receive thread calls back into members declared after it
    [[nodiscard]] bool IsProtocol2() const noexcept { return _p2 != nullptr; }
    [[nodiscard]] bool IsStandardProtocol1() const noexcept { return _standardP1; }
    /// Packets lost on the way from the radio; empty for a Protocol 2 radio, which is not counted.
    [[nodiscard]] std::optional<std::uint64_t> LostPackets() const noexcept {
        return _hl2 ? std::optional<std::uint64_t>(_hl2->LostPackets()) : std::nullopt;
    }
    /// True for a radio this program only listens to (a standard Protocol 1 ANAN, or a Protocol 2 radio without "Allow transmit").
    [[nodiscard]] bool IsReceiveOnly() const noexcept { return _standardP1 || (_p2 != nullptr && !_p2->TransmitAllowed()); }

    // --- forwarded to the Hermes Lite 2 session; no-ops (or the Protocol 2 equivalent) on a Protocol 2 radio ---
    void SetReceiverFrequency(int receiverIndex, uint32_t hz);
    void SetTxFrequency(uint32_t hz);
    void SetMaxReceiveFrequencyHz(uint32_t hz);
    void SetGeneralConfig(int receiverCount, hl2::protocol::HermesSampleRate rate, bool rxAntennaBit = false, int openCollectorOutputs = 0,
                          bool bandVolts = false, bool disablePsSync = false, bool duplexMode = false);
    void SetResetOnDisconnect(bool enabled);
    /// PureSignal enable bit (register 0x0a bit 22) - a real Hermes-Lite 2 only; any other radio ignores it. Used by the listen-only feedback check.
    void SetPureSignalFeedback(bool on);
    void SetTxLnaGain(bool enable, int gainValue);   // HL2 only: hardware-managed LNA gain during transmit (PureSignal feedback level)
    [[nodiscard]] bool Transmitting() const noexcept { return (_hl2 && _hl2->Transmitting()) || (_p2 && _p2->Keyed()); }
    [[nodiscard]] bool SupportsPureSignalCheck() const noexcept { return _p2 == nullptr && !_standardP1; }
    void SetRxGainFullRange(int gainValue);
    void SendI2C(int bus, bool isRead, bool stopCondition, int deviceAddress, int controlByte, int dataByte);
    void SetAntennaAndPaState(bool paEnabled, int driveLevel = 0);
    void SetTxLatencyAndPttHang(int txLatencyMs, int pttHangMs);
    void SetCwSetup(bool enabled, int sidetoneLevel, int rfDelayMs, int hangMs, int sidetoneHz, int speedWpm, int weight);
    /// False when a Protocol 2 radio refused to go on the air (TxError() says why). Other radios always true.
    bool StartTx(bool paEnabled = true, int driveLevel = 0);
    [[nodiscard]] const std::string& TxError() const noexcept { return _p2TxError; }
    /// True once after a Protocol 2 radio unkeyed by itself.
    [[nodiscard]] bool TakeTransmitDropped() { return _p2 && _p2->TakeTransmitDropped(); }
    void StopTx();
    void SendTxChunk(std::span<const uint8_t> chunk1008Bytes);
    /// The gain value that means "no attenuation" (MainWindow::kRxGainBaseline); a Protocol 2 radio turns gain values below it into step attenuator dB.
    void SetGainBaseline(int baseline) { _gainBaseline = baseline; }
    void StartIq();
    void StopIq();
    void StartReceiving(int receiverCount, hl2::protocol::RadioSession::MultiReceiverSamplesCallback onSamplesPerReceiver);
    void StopReceiving();
    void OnForwardPowerRawUpdated(hl2::protocol::RadioSession::ForwardPowerCallback cb);
    void OnReflectedPowerRawUpdated(hl2::protocol::RadioSession::ReflectedPowerCallback cb);
    void OnAdcOverloadChanged(hl2::protocol::RadioSession::AdcOverloadCallback cb);
    void OnHardwarePttChanged(hl2::protocol::RadioSession::HardwarePttCallback cb);
    void OnI2CResponseReceived(hl2::protocol::RadioSession::I2CResponseCallback cb);

private:
    RadioLink() = default;

    std::unique_ptr<hl2::protocol::RadioSession> _hl2;
    std::unique_ptr<hl2::protocol2::Session> _p2;
    bool _standardP1 = false;
    int _p2DdcCount = 1;
    int _p2RateKsps = 192;
    std::mutex _p2TxMutex;                                      // the transmit interpolator is reset on the GUI thread, used on the sender thread
    hl2::protocol2::InterpolatingResampler _p2TxUp{4};          // the app makes 48 kHz, the radio takes 192 kHz
    std::vector<hl2::protocol2::IqSampleF> _p2TxIn, _p2TxOut;
    std::string _p2TxError;
    int _gainBaseline = 31;
    hl2::protocol::RadioSession::ForwardPowerCallback _p2ForwardPower;
    hl2::protocol::RadioSession::ReflectedPowerCallback _p2ReflectedPower;
    bool _p2Started = false;
    hl2::protocol::RadioSession::AdcOverloadCallback _p2AdcOverload;
    bool _p2LastOverload = false;
};

/// Board ids of radios that speak standard Protocol 1 (ANAN-10/10E/100/100B/100D/200D, Orion MkII family); the Hermes Lite 2 reports 6.
[[nodiscard]] constexpr bool IsStandardProtocol1Board(uint8_t boardId) noexcept { return boardId >= 1 && boardId <= 5; }

/// Settings written by Settings > Radio Options (QSettings keys radio/type, radio/p2DspClockHz, radio/p2RateKsps, radio/p2RxAntenna,
/// radio/p2TxTesting, radio/p2TxDriveLimit).
struct Protocol2Choice {
    bool enabled = false;
    double dspClockHz = hl2::protocol2::kDefaultDspClockHz;
    int rateKsps = 192;   // radio-side receive rate: 48, 96 or 192; the app always works at 192 kHz, so lower rates are interpolated up
    int rxAntenna = 1;    // ANT 1, 2 or 3 (radio/p2RxAntenna); on an ANAN it is the transmit socket too
    bool brick2 = false;  // radio/type 3
    bool txTesting = false;     // radio/p2TxTesting: "Allow transmit (testing)"
    int txDriveLimit = 10;      // radio/p2TxDriveLimit, percent of the radio's full drive
    static Protocol2Choice FromSettings();
};

/// Finds a Protocol 2 radio and prepares (does not start) a link to it. The returned HermesLite2Info carries the
/// reply's identity (MAC, board type, firmware, address, adapter) so the existing connect flow can show it; `error`
/// is filled when nothing was found. `ddcCount` is how many receivers to run (1 or 2).
[[nodiscard]] std::optional<hl2::protocol::HermesLite2Info> ConnectProtocol2(std::optional<asio::ip::address_v4> adapter, int ddcCount,
                                                                              const Protocol2Choice& choice, std::unique_ptr<RadioLink>& link,
                                                                              std::string& error);

}  // namespace hl2::gui
