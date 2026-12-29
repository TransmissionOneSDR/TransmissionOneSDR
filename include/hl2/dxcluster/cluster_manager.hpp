#pragma once

#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "hl2/dxcluster/cluster_connection.hpp"

// DX Cluster Phase 1 (2026-08-14, the project plan) - Owns every
// simultaneous DX cluster connection, keyed by normalized "host:port" - a
// Qt UI naturally wants to look a connection up by the same hostport
// string the user typed/saved, rather than an opaque numeric id.
namespace hl2::dxcluster {

class ClusterManager {
public:
    using StatusCallback = std::function<void(ClusterConnection&)>;
    using SpotCallback = std::function<void(const Spot&)>;
    using RawTextCallback = std::function<void(const std::string& hostPort, const std::string& text)>;

    ClusterManager();
    ~ClusterManager();

    ClusterManager(const ClusterManager&) = delete;
    ClusterManager& operator=(const ClusterManager&) = delete;

    /// Strips an optional ws(s):// prefix and appends the default port
    /// 7300 if none was given, applied once here so every caller
    /// (saved-server connect, "add and connect", Connect All) gets
    /// identical dedup behavior regardless of exactly how the host string
    /// was typed.
    [[nodiscard]] static std::string NormalizeHostPort(const std::string& hostPort);

    /// No-ops if already connected/connecting to this exact hostport, so
    /// Connect All doesn't spin up a duplicate socket for a server the
    /// user (or a prior Connect All) already reached. Thread-safe - call
    /// from the GUI thread.
    ClusterConnection& ConnectOne(const std::string& hostPort, const std::string& call);
    void ConnectAll(const std::vector<std::string>& hostPorts, const std::string& call);
    void DisconnectOne(const std::string& hostPort);
    void DisconnectAll();

    void SendToAll(const std::string& cmd);
    void SendOne(const std::string& hostPort, const std::string& cmd);

    [[nodiscard]] std::vector<ClusterConnection*> Connections() const;

    /// Callbacks fire on WHICHEVER ClusterConnection's own background
    /// io-thread produced the event - never a single shared thread, and
    /// never the thread that called ConnectOne/SendToAll/etc. A GUI
    /// subscriber MUST marshal to its own thread (see dx_cluster_panel.cpp).
    void OnStatusChanged(StatusCallback cb) { _onStatusChanged = std::move(cb); }
    /// Merged spot stream - deduped here (same call + freq within 1.0kHz +
    /// arrived within the last 30s, regardless of which server it came
    /// from) before forwarding, matching the plan's own dedup spec
    /// (hoisted into the manager here so every subscriber -
    /// GUI panel, a future map view - gets one already-deduped stream
    /// instead of each needing to reimplement the same check).
    void OnSpotReceived(SpotCallback cb) { _onSpotReceived = std::move(cb); }
    void OnRawTextReceived(RawTextCallback cb) { _onRawTextReceived = std::move(cb); }

private:
    static constexpr double kDedupFreqToleranceKhz = 1.0;
    static constexpr std::chrono::seconds kDedupWindow{30};
    static constexpr size_t kMaxDedupHistory = 500;

    [[nodiscard]] bool IsDuplicate(const Spot& spot) const;

    mutable std::mutex _mutex;
    std::unordered_map<std::string, std::unique_ptr<ClusterConnection>> _connections;

    // Recent-spot history for cross-server dedup - guarded by _mutex (spot
    // callbacks can fire concurrently from several connections' own
    // io-threads at once).
    std::vector<Spot> _recentSpots;

    StatusCallback _onStatusChanged;
    SpotCallback _onSpotReceived;
    RawTextCallback _onRawTextReceived;
};

} // namespace hl2::dxcluster
