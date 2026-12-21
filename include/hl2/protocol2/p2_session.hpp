#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <vector>

#include <asio/ip/address_v4.hpp>
#include <asio/ip/udp.hpp>

#include "hl2/protocol2/p2_alex.hpp"
#include "hl2/protocol2/p2_packets.hpp"
#include "hl2/protocol2/p2_tx.hpp"

// Protocol 2 session (2026-10-22; transmit added 2026-12-03, TESTING). Starts a radio the way the spec describes (General, DDC
// specific, DUC specific, then a High Priority packet with the run bit), keeps it alive with a High Priority
// packet every 100 ms, demultiplexes what comes back by the radio's source port, and hands out DDC I/Q and
// status. It keys the transmitter only through Key(), and only when SessionConfig::txAllowed was set by the operator: otherwise PTT bits,
// drive, PA enable and the transmit I/Q stream are never sent. Transmit has never been run on a real radio.
//
// The app drives it through RadioLink (app/hl2_gui/radio_link.hpp). Not run against real hardware; tests and a stand-in radio
// drive it. Separate from the Hermes Lite 2 session on purpose.
namespace hl2::protocol2 {

struct SessionConfig {
    asio::ip::address_v4 radioAddress;
    uint16_t radioPortBase = 1024;       // the radio's discovery/general port; the others follow the spec offsets from it
    uint8_t adcCount = 1;                // from the board (discovery reply / capabilities)
    int ddcCount = 1;                    // DDCs to run, each on ADC0 unless told otherwise
    uint16_t sampleRateKsps = 192;       // 48/96/192/384/768/1536
    double dspClockHz = kDefaultDspClockHz;
    bool txAllowed = false;              // the operator's "Allow transmit (testing)" choice; without it Key() always refuses
    int txDriveLimitPercent = 10;        // the most drive ever sent, as a percentage of the radio's full 0-255
    RadioProfile profile = RadioProfile::Anan;
    uint8_t boardType = 0;               // from the discovery reply; picks the receive filters (0 = none are touched)
    int rxAntenna = 1;                   // ANT 1, 2 or 3
};

class Session {
public:
    using DdcCallback = std::function<void(int ddc, std::span<const IqSampleF> samples)>;
    using StatusCallback = std::function<void(const HighPriorityStatus& status)>;

    explicit Session(SessionConfig config);
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    /// Callbacks run on the receive thread; set them before Start().
    void SetDdcCallback(DdcCallback cb) { _ddcCallback = std::move(cb); }
    void SetStatusCallback(StatusCallback cb) { _statusCallback = std::move(cb); }

    /// Opens the socket, sends the setup packets and the run command, starts the receive and keep-alive threads.
    [[nodiscard]] bool Start(std::string* error = nullptr);
    /// Sends run = 0 and stops the threads. Safe to call twice.
    void Stop();
    [[nodiscard]] bool Running() const { return _running.load(); }

    void SetDdcFrequencyHz(int ddc, double hz);
    void SetStepAttenuatorDb(int adc, int db);
    void SetOpenCollector(uint8_t bits);

    // --- transmit (testing) ---
    [[nodiscard]] bool TransmitAllowed() const { return _config.txAllowed && CanTransmit(_config.profile, _config.boardType, _config.dspClockHz); }
    void SetTxFrequencyHz(double hz);
    /// Puts the radio on the air. appDriveStep is the app's 0-15 drive; it is scaled and capped by the testing limit. Refuses (returns
    /// false, nothing sent) unless transmit is allowed, the radio's status packets are arriving and the frequency is inside 1.5-54 MHz.
    [[nodiscard]] bool Key(int appDriveStep, bool paEnable, std::string* error = nullptr);
    void SetDriveStep(int appDriveStep);
    /// Back to receive. Safe to call when not keyed.
    void Unkey();
    [[nodiscard]] bool Keyed() const { return _keyed.load(); }
    /// True once after the session unkeyed by itself (status stopped, or the frequency left the transmit range), so the app can release its buttons.
    [[nodiscard]] bool TakeTransmitDropped() { return _dropped.exchange(false); }
    /// Transmit I/Q at 192 ksps. Dropped unless keyed.
    void SendTxIq(std::span<const IqSampleF> samples);

    /// Counters for diagnostics (receive thread writes, anyone reads).
    [[nodiscard]] uint64_t DdcPacketsReceived() const { return _ddcPackets.load(); }
    [[nodiscard]] uint64_t DdcSequenceGaps() const { return _sequenceGaps.load(); }
    [[nodiscard]] uint16_t LocalPort() const { return _localPort.load(); }

private:
    void ReceiveLoop();
    void KeepAliveLoop();
    void SendSetupPackets();
    void SendHighPriority();
    void SendGeneral(bool paEnable);
    void SendDucSpecific(bool keyed, bool onlyWhileKeyed = false);
    void SendTo(std::span<const uint8_t> data, uint16_t radioPortOffset);

    SessionConfig _config;
    DdcCallback _ddcCallback;
    StatusCallback _statusCallback;

    struct Impl;
    std::unique_ptr<Impl> _impl;

    std::atomic<bool> _running{false};
    std::atomic<uint16_t> _localPort{0};
    std::atomic<uint64_t> _ddcPackets{0}, _sequenceGaps{0};
    std::thread _receiveThread, _keepAliveThread;

    std::mutex _socketMutex;             // serialises sends with the socket being closed in Stop()
    std::mutex _stateMutex;              // guards _highPriority and the sequence counters
    HighPriorityPacket _highPriority;
    std::array<double, 2> _rxHz{};       // the first two receivers' frequencies, for the receive filters
    double _txHz = 0.0;
    uint8_t _drive = 0;
    std::atomic<bool> _dropped{false};
    std::atomic<bool> _keyed{false};
    std::atomic<int64_t> _lastStatusMs{0};   // steady clock; 0 = no status packet yet
    std::mutex _txMutex;                 // guards the transmit I/Q buffer and its sequence number
    std::vector<IqSampleF> _txPending;
    uint32_t _txIqSeq = 0;
    uint32_t _generalSeq = 0, _ddcSeq = 0, _ducSeq = 0, _highPrioritySeq = 0;
};

}  // namespace hl2::protocol2
