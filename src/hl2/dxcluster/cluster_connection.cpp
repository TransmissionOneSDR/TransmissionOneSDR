#include "hl2/dxcluster/cluster_connection.hpp"

#include <algorithm>
#include <cctype>
#include <exception>
#include <regex>

#include <asio/connect.hpp>
#include <asio/post.hpp>
#include <asio/write.hpp>

namespace hl2::dxcluster {

namespace {

std::string ToLowerCopy(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

bool ContainsCI(const std::string& lowerHaystack, const char* needle) { return lowerHaystack.find(needle) != std::string::npos; }

std::string Trim(const std::string& s) {
    size_t begin = s.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) return "";
    size_t end = s.find_last_not_of(" \t\r\n");
    return s.substr(begin, end - begin + 1);
}

const std::regex kDxspiderPromptRegex(R"(dxspider\s*>)", std::regex::icase | std::regex::optimize);

std::pair<std::string, int> ParseHostPort(const std::string& hostPort) {
    auto colon = hostPort.find(':');
    if (colon == std::string::npos) return {hostPort, ClusterConnection::kDefaultPort};
    std::string host = hostPort.substr(0, colon);
    int port = ClusterConnection::kDefaultPort;
    try {
        port = std::stoi(hostPort.substr(colon + 1));
    } catch (...) {
        port = ClusterConnection::kDefaultPort;
    }
    return {host, port};
}

std::string ComputeSourceLabel(const std::string& host) {
    std::string label = host.substr(0, host.find('.'));
    std::string upper = label;
    std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return upper;
}

} // namespace

ClusterConnection::ClusterConnection(std::string hostPort, std::string call)
    : _workGuard(asio::make_work_guard(_io)), _socket(_io), _resolver(_io), _callsignTimer(_io), _reconnectTimer(_io),
      _watchdogTimer(_io), _hostPort(std::move(hostPort)), _call(std::move(call)) {
    auto [host, port] = ParseHostPort(_hostPort);
    _host = host;
    _port = port;
    _sourceLabel = ComputeSourceLabel(_host);
}

ClusterConnection::~ClusterConnection() {
    _stopping = true;
    Disconnect();
    _workGuard.reset();
    _io.stop();
    if (_ioThread.joinable()) _ioThread.join();
}

void ClusterConnection::Start() {
    _wantsConnection = true;
    _ioThread = std::thread([this] { _io.run(); });
    asio::post(_io, [this] {
        ConnectAndRun();
        ScheduleWatchdogTick();
    });
}

namespace {
// This project's own vendored asio version only exposes the throwing
// cancel() overload on basic_waitable_timer (no error_code overload) -
// same real constraint radio_session.cpp's own destructor already works
// around (see its own remarks) - sockets DO have the non-throwing
// overload, timers don't.
void CancelTimerBestEffort(asio::steady_timer& timer) {
    try {
        timer.cancel();
    } catch (const std::exception&) {
        // Best-effort - the timer may already be inactive, which is fine.
    }
}
} // namespace

void ClusterConnection::Disconnect() {
    _wantsConnection = false;
    CancelTimerBestEffort(_callsignTimer);
    CancelTimerBestEffort(_reconnectTimer);
    CancelTimerBestEffort(_watchdogTimer);
    asio::error_code ec;
    _socket.close(ec);
    SetState(ClusterConnectionState::Disconnected);
}

void ClusterConnection::SendCommand(const std::string& cmd) {
    asio::post(_io, [this, cmd] {
        if (_loginState < 1) return;
        WriteLine(cmd);
    });
}

void ClusterConnection::SetState(ClusterConnectionState state) {
    _state.store(state);
    if (_onStatusChanged) _onStatusChanged(*this);
}

void ClusterConnection::ConnectAndRun() {
    _loginState = 0;
    _shdxSent = false;
    _buffer.clear();
    _lastDataAt = std::chrono::steady_clock::now();
    _lastSpotAt = std::chrono::steady_clock::now();
    SetState(ClusterConnectionState::Connecting);

    // Synchronous resolve, deliberately - this connection's io_context is
    // exclusive to its own dedicated thread (see this class's own header
    // remarks), so blocking that one thread for the brief duration of a
    // DNS lookup doesn't stall any other connection or the GUI thread.
    asio::error_code ec;
    auto endpoints = _resolver.resolve(_host, std::to_string(_port), ec);
    if (ec) {
        OnReadLoopEnded();
        return;
    }

    asio::async_connect(
        _socket, endpoints, [this](const asio::error_code& connectEc, const asio::ip::tcp::endpoint&) { OnConnected(connectEc); });
}

void ClusterConnection::OnConnected(const asio::error_code& ec) {
    if (ec) {
        TeardownSocket();
        OnReadLoopEnded();
        return;
    }

    _everConnected = true; // see OnReadLoopEnded's own remarks
    SetState(ClusterConnectionState::Connected);

    // Auto-send callsign after a short delay (let the banner arrive
    // first) unless a login-keyword trigger in OnData fires it sooner -
    // a 600ms timer racing the keyword-triggered path.
    ScheduleCallsignTimer();
    ReadOnce();
}

void ClusterConnection::ScheduleCallsignTimer() {
    _callsignTimer.expires_after(kCallsignSendDelay);
    _callsignTimer.async_wait([this](const asio::error_code& ec) {
        if (ec) return; // cancelled - teardown, or already sent via keyword trigger doesn't cancel this timer but loginState guard below covers it
        if (_loginState == 0) SendCallsign();
    });
}

void ClusterConnection::ReadOnce() {
    _socket.async_read_some(asio::buffer(_recvBuffer), [this](const asio::error_code& ec, size_t bytesRead) {
        if (ec) {
            TeardownSocket();
            OnReadLoopEnded();
            return;
        }
        OnData(std::string(_recvBuffer.data(), bytesRead));
        ReadOnce();
    });
}

void ClusterConnection::OnData(const std::string& text) {
    _lastDataAt = std::chrono::steady_clock::now();
    _buffer += text;

    if (_onRawTextReceived) {
        std::string cleaned = text;
        cleaned.erase(std::remove(cleaned.begin(), cleaned.end(), '\a'), cleaned.end());
        cleaned = Trim(cleaned);
        _onRawTextReceived(*this, cleaned);
    }

    std::string lower = ToLowerCopy(_buffer);

    if (_loginState == 0 &&
        (ContainsCI(lower, "login") || ContainsCI(lower, "call:") || ContainsCI(lower, "callsign") ||
         ContainsCI(lower, "enter your") || ContainsCI(lower, "your call") || ContainsCI(lower, "log:"))) {
        SendCallsign();
        _buffer.clear();
        return;
    }

    if (_loginState == 1 &&
        (ContainsCI(lower, "hello") || ContainsCI(lower, "welcome") || ContainsCI(lower, "dxspider") ||
         ContainsCI(lower, "connected") || ContainsCI(lower, "good") || ContainsCI(lower, "dx de"))) {
        _loginState = 2;
        _reconnectAttempts = 0;
        SetState(ClusterConnectionState::Live);
        // Deliberately NOT clearing _buffer here (audit finding 2026-08-29,
        // real bug) - DXSpider nodes commonly flush a backlog of spots
        // immediately after login, and the welcome banner's own detection
        // string can include "dx de" (the exact prefix of a real spot
        // line), so any spot(s) that arrived in the SAME read as the
        // banner text were being silently wiped out here before the
        // spot-parsing loop below ever ran. Falling through and letting
        // that loop scan the buffer normally is safe: TryParseLiveSpot/
        // TryParseHistorySpot both regex-match against a specific spot
        // format and cleanly return nullopt for the banner text itself,
        // same tolerant handling every other non-spot line already gets.
    }

    if (_loginState >= 1 && !_shdxSent && std::regex_search(_buffer, kDxspiderPromptRegex)) {
        WriteLine("sh/dx/20");
        _shdxSent = true;
    }

    size_t consumed = 0;
    size_t idx;
    while ((idx = _buffer.find('\n', consumed)) != std::string::npos) {
        std::string line = _buffer.substr(consumed, idx - consumed);
        consumed = idx + 1;
        auto spot = SpotParser::TryParseLiveSpot(line);
        if (!spot.has_value()) spot = SpotParser::TryParseHistorySpot(line);
        if (spot.has_value()) {
            _lastSpotAt = std::chrono::steady_clock::now();
            spot->src = _sourceLabel;
            if (_onSpotReceived) _onSpotReceived(*this, *spot);
        }
    }
    _buffer.erase(0, consumed);
    if (_buffer.size() > 4096) _buffer.erase(0, _buffer.size() - 2048);
}

void ClusterConnection::SendCallsign() {
    _loginState = 1;
    WriteLine(_call);
}

void ClusterConnection::WriteLine(const std::string& text) {
    auto buffer = std::make_shared<std::string>(text + "\r\n");
    asio::async_write(_socket, asio::buffer(*buffer), [buffer](const asio::error_code&, size_t) {
        // Errors deliberately ignored - the connection is going down
        // anyway, and the read loop will observe it.
    });
}

void ClusterConnection::TeardownSocket() {
    CancelTimerBestEffort(_callsignTimer);
    asio::error_code ec;
    _socket.close(ec);
}

void ClusterConnection::OnReadLoopEnded() {
    if (!_wantsConnection.load() || _stopping.load()) return; // Disconnect() already set the final state

    // Real bug found live, 2026-08-28 (user: "when spotting cluster
    // servers report no connection do not keep retrying") - a server
    // that never even completed a TCP connect (DNS failure, connection
    // refused - i.e. it never reached OnConnected with a clean error
    // code even once) was retried up to kMaxReconnectAttempts times with
    // kReconnectDelay between each, the exact same as a connection that
    // WAS live and then dropped. Retrying makes sense for the latter
    // (transient network blips on a server that's proven reachable) but
    // not the former (a server that's unreachable/wrong-address/refusing
    // won't start working just because we wait 5s and try again) - skip
    // the retry budget entirely and go straight to Failed the first time
    // a connection that's never once succeeded fails again.
    if (!_everConnected) {
        SetState(ClusterConnectionState::Failed);
        return;
    }

    _reconnectAttempts++;
    if (_reconnectAttempts >= kMaxReconnectAttempts) {
        SetState(ClusterConnectionState::Failed);
        return;
    }
    SetState(ClusterConnectionState::Reconnecting);
    ScheduleReconnect();
}

void ClusterConnection::ScheduleReconnect() {
    _reconnectTimer.expires_after(kReconnectDelay);
    _reconnectTimer.async_wait([this](const asio::error_code& ec) {
        if (ec) return; // cancelled - Disconnect() during the wait
        if (!_wantsConnection.load()) return;
        ConnectAndRun();
    });
}

void ClusterConnection::ScheduleWatchdogTick() {
    _watchdogTimer.expires_after(kWatchdogInterval);
    _watchdogTimer.async_wait([this](const asio::error_code& ec) {
        if (ec) return; // cancelled - Disconnect()/destruction
        CheckWatchdog();
        ScheduleWatchdogTick();
    });
}

void ClusterConnection::CheckWatchdog() {
    auto state = _state.load();
    if (state != ClusterConnectionState::Connected && state != ClusterConnectionState::Live) return;

    auto now = std::chrono::steady_clock::now();
    if (now - _lastDataAt > kIdleTimeout) {
        TeardownSocket(); // read loop observes the closed socket and falls into the normal reconnect path
        return;
    }
    if (state == ClusterConnectionState::Live && now - _lastSpotAt > kSpotStaleThreshold) {
        WriteLine("sh/dx/5");
        _lastSpotAt = now; // avoid re-sending every watchdog tick until genuinely stale again
    }
}

} // namespace hl2::dxcluster
