#pragma once

#include <string>

#include <QHostAddress>
#include <QString>
#include <QUrl>

// Access control for the TCI server, 2026-09-19 (remote-operation groundwork:
// a phone will connect to this server over the home network). Pure functions
// so they can be unit-tested without a socket. Two independent layers:
//
//  1. LAN-only: a peer must be on the local network (loopback, RFC1918
//     private, link-local, or the IPv6 equivalents). Always enforced - there
//     is no setting to let a public address in, so port-forwarding the port
//     to the internet does not expose the radio.
//  2. Optional access token, presented by the client in the WebSocket URL
//     (ws://host:port/?token=...). Blank token = no token required (keeps
//     token-less legacy TCI clients such as loggers/ATU controllers working).
//     The token becomes mandatory once remote TX/PTT is added.
namespace hl2::tci {

/// True for loopback, 10/8, 172.16/12, 192.168/16, 169.254/16, ::1, fc00::/7
/// and fe80::/10. IPv4-mapped IPv6 addresses (::ffff:a.b.c.d) are unwrapped
/// first, since dual-stack sockets report IPv4 peers that way.
[[nodiscard]] bool IsLocalNetworkAddress(const QHostAddress& address);

/// True for Tailscale's CGNAT range 100.64.0.0/10 (Tailscale's IPv6 range fd7a:115c:a1e0::/48 is already
/// covered by IsLocalNetworkAddress as unique-local). This range is NOT "local network": it is only ever
/// reached through a VPN the owner set up, and only accepted when the operator turns the setting on.
[[nodiscard]] bool IsTailscaleAddress(const QHostAddress& address);

enum class PeerVerdict { Allowed, OutsideLocalNetwork, TokenRequiredForRemote };

/// Decides whether a connecting peer may be served at all (before the token itself is checked):
///  - local-network peers: always allowed;
///  - Tailscale peers: allowed only when `allowTailscale` is on AND a token is configured (a remote path with no
///    token would be an open door, so it is refused instead);
///  - everything else (the public internet included): refused, always.
[[nodiscard]] PeerVerdict JudgePeer(const QHostAddress& address, bool allowTailscale, bool tokenConfigured);

/// Constant-time comparison (no early exit on the first differing character),
/// so response timing does not leak how much of a guessed token was right.
/// An empty `expected` never matches - callers must check "is a token
/// required" separately.
[[nodiscard]] bool TokenMatches(const QString& supplied, const QString& expected);

/// The `token` query parameter of a WebSocket request URL, or empty.
[[nodiscard]] QString TokenFromUrl(const QUrl& url);

/// The request says it is the CT dial (`client=t1dial`) and does not come from a web page. Says nothing about where it comes from.
[[nodiscard]] bool IsDialRequest(const QUrl& url, const QString& origin);

/// Is this the Loupedeck CT dial on this PC? The connection must come from this PC itself (loopback), must not come from a web
/// page (browsers always send an Origin; the dial sends none) and must say so with "?client=t1dial". See
/// TciServer::SetAllowLocalDial.
[[nodiscard]] bool IsLocalDialRequest(const QHostAddress& peer, const QUrl& url, const QString& origin);
/// The only commands obeyed from a dial that got in without the token: tuning, receive volume, meters, the rotator, reporting its
/// screen and the receiver settings (filter width, AGC, squelch, noise blanker, noise reduction, notch). Never transmit, drive or hardware.
[[nodiscard]] bool IsLocalDialCommand(const std::string& lowercaseName);

/// Is this the Origin of a page from the internet? A browser lets any page open a WebSocket to this PC or the home network and
/// always says where the page came from; programs (the phone app, loggers, the dial) say nothing. False for no Origin, a local file,
/// and a page served from this PC or the home network. True for anything else, "null" included (a page can arrange to send that).
[[nodiscard]] bool IsInternetWebOrigin(const QString& origin);

/// A fresh random token: 32 hex characters (128 bits) from the OS CSPRNG.
[[nodiscard]] QString GenerateAccessToken();

} // namespace hl2::tci
