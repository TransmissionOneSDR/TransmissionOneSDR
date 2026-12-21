#pragma once

#include <algorithm>
#include <string>
#include <vector>

// The DX cluster follows the radio's band: 11m CB has its own servers and its own callsign, the ham bands have theirs.
namespace hl2::dxcluster {

/// True if a live connection must be closed when the app moves to the log whose servers are `keep` and whose saved callsign is `call`:
/// it is logged in with a different callsign (it is then re-opened with the right one if it is in `keep`), or it belongs only to the
/// other log's list. A server in both lists with the same callsign stays connected.
[[nodiscard]] inline bool ShouldDropForLog(const std::string& hostPort, const std::string& connectionCall, const std::string& call,
                                           const std::vector<std::string>& keep, const std::vector<std::string>& other) {
    if (connectionCall != call) return true;
    const auto has = [&](const std::vector<std::string>& list) { return std::find(list.begin(), list.end(), hostPort) != list.end(); };
    return has(other) && !has(keep);
}

} // namespace hl2::dxcluster
