#include "hl2/dxcluster/cluster_manager.hpp"

#include <cmath>
#include <regex>

namespace hl2::dxcluster {

namespace {
std::string Trim(const std::string& s) {
    size_t begin = s.find_first_not_of(" \t\r\n");
    if (begin == std::string::npos) return "";
    size_t end = s.find_last_not_of(" \t\r\n");
    return s.substr(begin, end - begin + 1);
}

const std::regex kWsPrefix(R"(^wss?://)", std::regex::icase | std::regex::optimize);
} // namespace

ClusterManager::ClusterManager() = default;

ClusterManager::~ClusterManager() { DisconnectAll(); }

std::string ClusterManager::NormalizeHostPort(const std::string& hostPort) {
    std::string hp = Trim(std::regex_replace(hostPort, kWsPrefix, ""));
    if (hp.find(':') == std::string::npos) hp += ":7300";
    return hp;
}

ClusterConnection& ClusterManager::ConnectOne(const std::string& hostPort, const std::string& call) {
    std::string hp = NormalizeHostPort(hostPort);
    std::lock_guard<std::mutex> lock(_mutex);

    auto it = _connections.find(hp);
    if (it != _connections.end() && it->second->State() != ClusterConnectionState::Disconnected) {
        return *it->second;
    }

    auto conn = std::make_unique<ClusterConnection>(hp, call);
    ClusterConnection* raw = conn.get();

    raw->OnStatusChanged([this](ClusterConnection& c) {
        if (_onStatusChanged) _onStatusChanged(c);
    });
    raw->OnSpotReceived([this](ClusterConnection& /*c*/, const Spot& spot) {
        bool duplicate;
        {
            std::lock_guard<std::mutex> lk(_mutex);
            duplicate = IsDuplicate(spot);
            if (!duplicate) {
                _recentSpots.push_back(spot);
                if (_recentSpots.size() > kMaxDedupHistory) {
                    _recentSpots.erase(_recentSpots.begin(), _recentSpots.begin() + static_cast<long>(_recentSpots.size() - kMaxDedupHistory));
                }
            }
        }
        if (!duplicate && _onSpotReceived) _onSpotReceived(spot);
    });
    raw->OnRawTextReceived([this](ClusterConnection& c, const std::string& text) {
        if (_onRawTextReceived) _onRawTextReceived(c.HostPort(), text);
    });

    ClusterConnection& ref = *raw;
    _connections[hp] = std::move(conn);
    ref.Start();
    return ref;
}

void ClusterManager::ConnectAll(const std::vector<std::string>& hostPorts, const std::string& call) {
    for (const auto& hp : hostPorts) ConnectOne(hp, call);
}

void ClusterManager::DisconnectOne(const std::string& hostPort) {
    std::string hp = NormalizeHostPort(hostPort);
    std::unique_ptr<ClusterConnection> conn;
    {
        std::lock_guard<std::mutex> lock(_mutex);
        auto it = _connections.find(hp);
        if (it == _connections.end()) return;
        conn = std::move(it->second);
        _connections.erase(it);
    }
    // conn's destructor (below, at end of scope) disconnects + joins its
    // background thread - the explicit call here just requests the
    // teardown eagerly, as two explicit steps (Disconnect() then destroy).
    conn->Disconnect();
}

void ClusterManager::DisconnectAll() {
    std::vector<std::string> keys;
    {
        std::lock_guard<std::mutex> lock(_mutex);
        keys.reserve(_connections.size());
        for (auto& [k, v] : _connections) keys.push_back(k);
    }
    for (auto& k : keys) DisconnectOne(k);
}

void ClusterManager::SendToAll(const std::string& cmd) {
    std::lock_guard<std::mutex> lock(_mutex);
    for (auto& [k, v] : _connections) v->SendCommand(cmd);
}

void ClusterManager::SendOne(const std::string& hostPort, const std::string& cmd) {
    std::string hp = NormalizeHostPort(hostPort);
    std::lock_guard<std::mutex> lock(_mutex);
    auto it = _connections.find(hp);
    if (it != _connections.end()) it->second->SendCommand(cmd);
}

std::vector<ClusterConnection*> ClusterManager::Connections() const {
    std::lock_guard<std::mutex> lock(_mutex);
    std::vector<ClusterConnection*> result;
    result.reserve(_connections.size());
    for (auto& [k, v] : _connections) result.push_back(v.get());
    return result;
}

bool ClusterManager::IsDuplicate(const Spot& spot) const {
    auto now = std::chrono::system_clock::now();
    for (const auto& existing : _recentSpots) {
        if (existing.dx != spot.dx) continue;
        if (std::abs(existing.freqKhz - spot.freqKhz) >= kDedupFreqToleranceKhz) continue;
        if (now - existing.timestamp >= kDedupWindow) continue;
        return true;
    }
    return false;
}

} // namespace hl2::dxcluster
