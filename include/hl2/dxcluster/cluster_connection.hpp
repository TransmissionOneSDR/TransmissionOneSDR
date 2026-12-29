#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <functional>
#include <string>
#include <thread>

#include <asio/executor_work_guard.hpp>
#include <asio/io_context.hpp>
#include <asio/ip/tcp.hpp>
#include <asio/steady_timer.hpp>

#include "hl2/dxcluster/spot_parser.hpp"

// DX Cluster Phase 1 (2026-08-14, the project plan) - a real
// telnet DX cluster connection (login sequence, watchdog timings, reconnect
// budget/delay - see cluster_connection.cpp's own
// remarks for each). Owns its own asio::io_context on a dedicated
// background thread, matching this project's OWN established idiom
// (RadioSession/MetisDiscovery - see radio_session.hpp's own remarks) -
// deliberately NOT Qt's Network module (this project already depends on
// asio) and NOT one io_context shared across every ClusterManager
// connection (each telnet session has its own independent login/watchdog/
// reconnect state machine; "one session, one thread" is this project's own
// convention, not a new one invented here).
namespace hl2::dxcluster {

enum class ClusterConnectionState { Connecting, Connected, Live, Reconnecting, Error, Failed, Disconnected };

/// One DX cluster telnet connection. All callbacks (OnStatusChanged/
/// OnSpotReceived/OnRawTextReceived) fire on THIS connection's own
/// background io-thread - never the thread that called Start()/
/// SendCommand()/Disconnect() - same convention as RadioSession's own
/// callbacks. A GUI subscriber MUST marshal to its own thread before
/// touching any widget (see dx_cluster_panel.cpp's own
/// QMetaObject::invokeMethod usage, matching main_window.cpp's existing
/// pattern for RadioSession's callbacks).
class ClusterConnection {
public:
    static constexpr int kDefaultPort = 7300;
    static constexpr int kMaxReconnectAttempts = 3;
    static constexpr std::chrono::seconds kReconnectDelay{5};
    static constexpr std::chrono::milliseconds kCallsignSendDelay{600};
    static constexpr std::chrono::minutes kIdleTimeout{10};
    static constexpr std::chrono::minutes kSpotStaleThreshold{3};
    static constexpr std::chrono::seconds kWatchdogInterval{60};

    using StatusCallback = std::function<void(ClusterConnection&)>;
    using SpotCallback = std::function<void(ClusterConnection&, const Spot&)>;
    using RawTextCallback = std::function<void(ClusterConnection&, const std::string&)>;

    /// hostPort: "host:port" - ClusterManager::NormalizeHostPort is
    /// expected to have already applied the default-port-7300 rule before
    /// this constructor runs (this class itself also defaults a missing
    /// port to kDefaultPort, so it's safe to construct directly too, e.g.
    /// from a test).
    ClusterConnection(std::string hostPort, std::string call);
    ~ClusterConnection();

    ClusterConnection(const ClusterConnection&) = delete;
    ClusterConnection& operator=(const ClusterConnection&) = delete;

    /// Starts the connection's own background lifetime (connect, log in,
    /// read until closed, reconnect up to the attempt budget) -
    /// fire-and-forget, observe progress via the callbacks below.
    void Start();

    /// Permanent teardown - unlike a socket error/close, this never
    /// reconnects. Safe to call from any thread.
    void Disconnect();

    /// Fire-and-forget command send (used for SH/DX, the free-text command
    /// box, and ClusterManager's SendToAll) - only actually sends once
    /// logged in (past the callsign send). Safe to call from any thread -
    /// internally posted onto this connection's own io_context.
    void SendCommand(const std::string& cmd);

    [[nodiscard]] ClusterConnectionState State() const { return _state.load(); }
    [[nodiscard]] const std::string& HostPort() const { return _hostPort; }
    [[nodiscard]] const std::string& Host() const { return _host; }
    [[nodiscard]] int Port() const { return _port; }
    /// The callsign this connection logs in with (fixed for its lifetime).
    [[nodiscard]] const std::string& Call() const { return _call; }
    /// The host's first dot-separated label, uppercased - stamped onto
    /// every Spot this connection parses.
    [[nodiscard]] const std::string& SourceLabel() const { return _sourceLabel; }

    void OnStatusChanged(StatusCallback cb) { _onStatusChanged = std::move(cb); }
    void OnSpotReceived(SpotCallback cb) { _onSpotReceived = std::move(cb); }
    void OnRawTextReceived(RawTextCallback cb) { _onRawTextReceived = std::move(cb); }

private:
    void ConnectAndRun();
    void OnConnected(const asio::error_code& ec);
    void ScheduleCallsignTimer();
    void ReadOnce();
    void OnData(const std::string& text);
    void SendCallsign();
    void WriteLine(const std::string& text);
    void TeardownSocket();
    void OnReadLoopEnded();
    void ScheduleReconnect();
    void ScheduleWatchdogTick();
    void CheckWatchdog();
    void SetState(ClusterConnectionState state);

    asio::io_context _io;
    asio::executor_work_guard<asio::io_context::executor_type> _workGuard;
    std::thread _ioThread;

    asio::ip::tcp::socket _socket;
    asio::ip::tcp::resolver _resolver;
    asio::steady_timer _callsignTimer;
    asio::steady_timer _reconnectTimer;
    asio::steady_timer _watchdogTimer;

    std::string _hostPort;
    std::string _host;
    int _port;
    std::string _call;
    std::string _sourceLabel;

    std::atomic<ClusterConnectionState> _state{ClusterConnectionState::Connecting};
    std::atomic<bool> _wantsConnection{true};
    std::atomic<bool> _stopping{false};

    // io-thread-only state below (never touched from any other thread,
    // a single-threaded-event-loop assumption).
    std::string _buffer;
    int _loginState = 0; // 0 = not sent, 1 = sent, 2 = live
    bool _shdxSent = false;
    int _reconnectAttempts = 0;
    /// Set once a TCP connect to this host:port has ever actually
    /// succeeded (OnConnected with no error) - see OnReadLoopEnded's own
    /// remarks for why this gates whether a failure retries at all.
    bool _everConnected = false;
    std::chrono::steady_clock::time_point _lastDataAt;
    std::chrono::steady_clock::time_point _lastSpotAt;
    std::array<char, 4096> _recvBuffer{};

    StatusCallback _onStatusChanged;
    SpotCallback _onSpotReceived;
    RawTextCallback _onRawTextReceived;
};

} // namespace hl2::dxcluster
