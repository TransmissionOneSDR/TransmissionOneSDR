#include "hl2/protocol2/p2_session.hpp"

#include <array>
#include <chrono>
#include <map>

#ifdef _WIN32
#include <winsock2.h>
#include <mstcpip.h>
#endif

#include "hl2/audio/pro_audio_thread.hpp"

#ifndef _WIN32
#include <poll.h>
#endif

namespace hl2::protocol2 {

namespace {
int64_t SteadyMs() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
constexpr int64_t kStatusStaleMs = 1000;
constexpr int kTxPrimePackets = 8;       // about 10 ms of silence ahead of the first real samples
constexpr uint16_t kDucIqOffset = 5;     // port 1029
}  // namespace

struct Session::Impl {
    asio::io_context io;
    asio::ip::udp::socket socket{io};
};

Session::Session(SessionConfig config) : _config(config), _impl(std::make_unique<Impl>()) {}

Session::~Session() { Stop(); }

void Session::SendTo(std::span<const uint8_t> data, uint16_t radioPortOffset) {
    std::lock_guard lock(_socketMutex);
    if (!_impl->socket.is_open()) return;
    asio::error_code ec;
    _impl->socket.send_to(asio::buffer(data.data(), data.size()),
                          asio::ip::udp::endpoint(_config.radioAddress, static_cast<uint16_t>(_config.radioPortBase + radioPortOffset)), 0, ec);
}

bool Session::Start(std::string* error) {
    if (_running.load()) return true;
    asio::error_code ec;
    auto& socket = _impl->socket;
    socket.open(asio::ip::udp::v4(), ec);
    if (!ec) socket.bind(asio::ip::udp::endpoint(asio::ip::udp::v4(), 0), ec);
    if (ec) {
        if (error) *error = "could not open a UDP socket: " + ec.message();
        return false;
    }
#ifdef _WIN32
    BOOL enable = FALSE;   // a stray ICMP unreachable must not surface as a receive error
    DWORD bytesReturned = 0;
    ::WSAIoctl(socket.native_handle(), SIO_UDP_CONNRESET, &enable, sizeof(enable), nullptr, 0, &bytesReturned, nullptr, nullptr);
#endif
    socket.set_option(asio::socket_base::receive_buffer_size(4 * 1024 * 1024), ec);
    _localPort = socket.local_endpoint(ec).port();
    socket.non_blocking(false, ec);
    socket.set_option(asio::detail::socket_option::integer<SOL_SOCKET, SO_RCVTIMEO>(200), ec);   // lets the receive loop notice Stop()

    {
        std::lock_guard lock(_stateMutex);
        // Frequencies, attenuator and open-collector bits set before Start() are kept (2026-12-01: the app tunes first, and clearing
        // them here left the radio on 0 Hz until the next retune).
        _highPriority.run = true;
    }
    _running = true;
    SendSetupPackets();
    SendHighPriority();
    _receiveThread = std::thread([this] { ReceiveLoop(); });
    _keepAliveThread = std::thread([this] { KeepAliveLoop(); });
    return true;
}

void Session::SendSetupPackets() {
    SendGeneral(false);
    {
    std::lock_guard lock(_stateMutex);
    DdcSpecificPacket ddc;
    ddc.sequence = _ddcSeq++;
    ddc.adcCount = _config.adcCount;
    for (int n = 0; n < _config.ddcCount && n < static_cast<int>(kMaxDdcs); ++n) ddc.ddc[n] = {true, 0, _config.sampleRateKsps, 24, 0};
    SendTo(BuildDdcSpecificPacket(ddc), 1);
    }
    SendDucSpecific(false);
}

void Session::SendGeneral(bool paEnable) {
    std::lock_guard lock(_stateMutex);
    GeneralPacket general;
    general.sequence = _generalSeq++;
    general.paEnable = paEnable;
    general.alexEnableMask = _config.profile == RadioProfile::Brick2 ? 0 : AlexEnableMask(_config.boardType);
    SendTo(BuildGeneralPacket(general), 0);
}

void Session::SendDucSpecific(bool keyed, bool onlyWhileKeyed) {
    std::lock_guard lock(_stateMutex);
    if (onlyWhileKeyed && !_keyed.load()) return;
    DucSpecificPacket duc;
    duc.sequence = _ducSeq++;
    if (keyed) duc.txStepAttenuatorDb = {kTxRxAttenuationDb, kTxRxAttenuationDb, kTxRxAttenuationDb};
    SendTo(BuildDucSpecificPacket(duc), 2);
}

void Session::SendHighPriority() {
    // Sent under the same lock it is built under: a keyed packet built just before Unkey() must not leave after the unkeyed ones.
    std::lock_guard lock(_stateMutex);
    _highPriority.sequence = _highPrioritySeq++;
    // The receive filters and antenna follow the frequencies. Until one is known they stay as they were (zero at the start).
    if (_config.profile == RadioProfile::Anan && (_rxHz[0] > 0.0 || _rxHz[1] > 0.0)) {
        const AlexWords alex = ReceiveAlexWords(_config.boardType, _rxHz[0], _rxHz[1], _config.rxAntenna);
        _highPriority.alex0 = alex.alex0;
        _highPriority.alex1 = alex.alex1;
    }
    // Transmit is laid over a copy, so that unkeying cannot leave anything of it behind.
    HighPriorityPacket out = _highPriority;
    if (_keyed.load() && TransmitFrequencyAllowed(_txHz)) {
        out.ptt[0] = true;
        out.drive = _drive;
        out.ducPhaseWord = PhaseWordFromHz(_txHz, _config.dspClockHz);
        out.stepAttenuatorAdc0Db = kTxRxAttenuationDb;
        out.stepAttenuatorAdc1Db = kTxRxAttenuationDb;
        if (_config.profile == RadioProfile::Brick2) {
            out.alex0 = kBrick2TransmitAlexWords.alex0;
            out.alex1 = kBrick2TransmitAlexWords.alex1;
            out.userOutputs = kBrick2TransmitUserOutputs;
            out.ddcPhaseWord[0] = out.ducPhaseWord;   // the Brick wants the first receiver on the transmit frequency while keyed
        } else {
            const AlexWords tx = AnanTransmitAlexWords({out.alex0, out.alex1}, _txHz, _config.rxAntenna);
            out.alex0 = tx.alex0;
            out.alex1 = tx.alex1;
        }
    } else if (_txHz > 0.0 && TransmitAllowed()) {
        out.ducPhaseWord = PhaseWordFromHz(_txHz, _config.dspClockHz);
    }
    SendTo(BuildHighPriorityPacket(out), 3);
}

void Session::SetDdcFrequencyHz(int ddc, double hz) {
    if (ddc < 0 || ddc >= static_cast<int>(kMaxDdcs)) return;
    {
        std::lock_guard lock(_stateMutex);
        _highPriority.ddcPhaseWord[ddc] = PhaseWordFromHz(hz, _config.dspClockHz);
        if (ddc < _config.ddcCount && ddc < static_cast<int>(_rxHz.size())) _rxHz[static_cast<size_t>(ddc)] = hz;
    }
    if (_running.load()) SendHighPriority();
}

void Session::SetStepAttenuatorDb(int adc, int db) {
    {
        std::lock_guard lock(_stateMutex);
        const uint8_t v = static_cast<uint8_t>(std::clamp(db, 0, 31));
        (adc == 1 ? _highPriority.stepAttenuatorAdc1Db : _highPriority.stepAttenuatorAdc0Db) = v;
    }
    if (_running.load()) SendHighPriority();
}

void Session::SetOpenCollector(uint8_t bits) {
    {
        std::lock_guard lock(_stateMutex);
        _highPriority.openCollector = bits & 0xFE;   // bits 1-7 only
    }
    if (_running.load()) SendHighPriority();
}

void Session::SetTxFrequencyHz(double hz) {
    if (!TransmitAllowed()) return;
    bool leave = false;
    {
        std::lock_guard lock(_stateMutex);
        _txHz = hz;
        leave = _keyed.load() && !TransmitFrequencyAllowed(hz);
    }
    if (leave) {
        Unkey();
        _dropped = true;
    } else if (_running.load()) SendHighPriority();
}

bool Session::Key(int appDriveStep, bool paEnable, std::string* error) {
    const auto refuse = [&](const char* why) {
        if (error) *error = why;
        return false;
    };
    if (!TransmitAllowed()) return refuse("transmit is not allowed for this radio");
    if (!_running.load()) return refuse("the radio is not running");
    const int64_t last = _lastStatusMs.load();
    if (last == 0 || SteadyMs() - last > kStatusStaleMs) return refuse("no recent status from the radio");
    {
        std::lock_guard lock(_stateMutex);
        if (!TransmitFrequencyAllowed(_txHz)) return refuse("the transmit frequency is outside 1.5 to 54 MHz");
        _drive = DriveByte(appDriveStep, _config.txDriveLimitPercent);
    }
    // The amplifier setting has to be in place before the key (the radio takes it on the change to transmit).
    SendGeneral(paEnable);
    std::this_thread::sleep_for(std::chrono::milliseconds(30));
    SendDucSpecific(true);
    {
        std::lock_guard lock(_txMutex);
        _txPending.clear();
        _keyed = true;
        _dropped = false;
        for (int i = 0; i < kTxPrimePackets; ++i) SendTo(BuildDucIqPacket(_txIqSeq++, {}), kDucIqOffset);
    }
    SendHighPriority();
    return true;
}

void Session::SetDriveStep(int appDriveStep) {
    {
        std::lock_guard lock(_stateMutex);
        _drive = DriveByte(appDriveStep, _config.txDriveLimitPercent);
    }
    if (_keyed.load()) SendHighPriority();
}

void Session::Unkey() {
    {
        std::lock_guard lock(_txMutex);
        if (!_keyed.exchange(false)) return;
        _txPending.clear();
    }
    {
        std::lock_guard lock(_stateMutex);
        _drive = 0;
    }
    for (int i = 0; i < 3; ++i) SendHighPriority();   // a lost packet must not leave the radio on the air
    SendDucSpecific(false);
    SendGeneral(false);
}

void Session::SendTxIq(std::span<const IqSampleF> samples) {
    std::lock_guard lock(_txMutex);
    if (!_keyed.load()) return;
    _txPending.insert(_txPending.end(), samples.begin(), samples.end());
    size_t used = 0;
    while (_txPending.size() - used >= kDucIqSamplesPerPacket) {
        SendTo(BuildDucIqPacket(_txIqSeq++, std::span<const IqSampleF>(_txPending).subspan(used, kDucIqSamplesPerPacket)), kDucIqOffset);
        used += kDucIqSamplesPerPacket;
    }
    _txPending.erase(_txPending.begin(), _txPending.begin() + static_cast<std::ptrdiff_t>(used));
}

void Session::KeepAliveLoop() {
    // The spec asks for a command packet at least every second (every 100 ms recommended) or the radio drops to standby.
    while (_running.load()) {
        for (int i = 0; i < 10 && _running.load(); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
        if (!_running.load()) break;
        if (_keyed.load()) {
            if (SteadyMs() - _lastStatusMs.load() > kStatusStaleMs) {
                Unkey();   // the radio has gone quiet: do not keep transmitting blind
                _dropped = true;
                continue;
            }
            SendDucSpecific(true, true);
        }
        SendHighPriority();
    }
}

void Session::ReceiveLoop() {
    const hl2::audio::ProAudioThread scheduler(L"Audio");   // see RadioSession's own io thread (performance audit finding 4, 2026-12-21)
    std::array<uint8_t, 2048> buffer{};
    std::map<int, uint32_t> lastSequence;   // by DDC
    asio::ip::udp::endpoint sender;
    std::vector<IqSampleF> unused;
    while (_running.load()) {
        asio::error_code ec;
#ifndef _WIN32
        // asio waits again after a receive time-out here, so wait with a limit first: that lets the loop see Stop().
        pollfd waiting{_impl->socket.native_handle(), POLLIN, 0};
        if (::poll(&waiting, 1, 200) <= 0) continue;
#endif
        const size_t n = _impl->socket.receive_from(asio::buffer(buffer), sender, 0, ec);
        if (ec || n == 0) continue;   // timeout (checks _running) or a stray error
        if (sender.address() != asio::ip::address(_config.radioAddress)) continue;   // only the radio itself may feed the receiver
        const int offset = static_cast<int>(sender.port()) - static_cast<int>(_config.radioPortBase);
        const std::span<const uint8_t> data(buffer.data(), n);
        if (offset == 1) {   // high priority status from the radio (port 1025 by default)
            if (const auto status = ParseHighPriorityStatus(data)) {
                _lastStatusMs = SteadyMs();
                if (_statusCallback) _statusCallback(*status);
            }
        } else if (offset >= 11 && offset < 11 + static_cast<int>(kMaxDdcs)) {   // DDC n I/Q (port 1035 + n)
            const int ddc = offset - 11;
            if (const auto packet = ParseDdcPacket(data)) {
                _ddcPackets++;
                const auto it = lastSequence.find(ddc);
                if (it != lastSequence.end() && packet->sequence != it->second + 1) _sequenceGaps++;
                lastSequence[ddc] = packet->sequence;
                if (_ddcCallback) _ddcCallback(ddc, packet->samples);
            }
        }
        // anything else (microphone on 1026, wideband) is ignored
    }
}

void Session::Stop() {
    Unkey();
    if (!_running.exchange(false)) return;
    if (_keepAliveThread.joinable()) _keepAliveThread.join();
    {
        std::lock_guard lock(_stateMutex);
        _highPriority.run = false;
    }
    SendHighPriority();   // tell the radio to stop streaming
    if (_receiveThread.joinable()) _receiveThread.join();
    std::lock_guard lock(_socketMutex);
    asio::error_code ec;
    _impl->socket.close(ec);
}

}  // namespace hl2::protocol2
