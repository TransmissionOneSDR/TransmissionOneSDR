#include <set>

#include <catch2/catch_test_macros.hpp>

#include "hl2/tci/tci_access_policy.hpp"

using namespace hl2::tci;

TEST_CASE("IsInternetWebOrigin tells a page from the internet from programs and local pages", "[tci]") {
    for (const char* origin : {"", "file://", "http://localhost", "http://localhost:8080", "https://127.0.0.1:3000", "http://[::1]:80",
                               "http://192.168.1.20:8000", "http://10.0.0.5", "http://shackpc:8080", "http://shack.local"}) {
        INFO(origin);
        CHECK_FALSE(IsInternetWebOrigin(QString(origin)));
    }
    for (const char* origin : {"https://example.com", "http://evil.example.org:50001", "https://8.8.8.8", "null",
                               "https://localhost.example.com", "http://192.168.1.20.example.com", "chrome-extension://abcdef.ghij", "rubbish"}) {
        INFO(origin);
        CHECK(IsInternetWebOrigin(QString(origin)));
    }
}

TEST_CASE("IsLocalNetworkAddress accepts loopback and the private IPv4 ranges", "[tci]") {
    for (const char* ip : {"127.0.0.1", "127.9.9.9", "10.0.0.1", "10.255.255.254", "172.16.0.1", "172.31.255.254",
                           "192.168.0.10", "192.168.1.200", "169.254.10.20"}) {
        INFO(ip);
        REQUIRE(IsLocalNetworkAddress(QHostAddress(QString(ip))));
    }
}

TEST_CASE("IsLocalNetworkAddress rejects public IPv4 addresses and the range boundaries", "[tci]") {
    for (const char* ip : {"8.8.8.8", "1.1.1.1", "203.0.113.5", "11.0.0.1", "172.15.255.255", "172.32.0.1",
                           "192.167.1.1", "192.169.1.1", "169.253.1.1", "126.0.0.1", "128.0.0.1", "0.0.0.0"}) {
        INFO(ip);
        REQUIRE_FALSE(IsLocalNetworkAddress(QHostAddress(QString(ip))));
    }
}

TEST_CASE("IsLocalNetworkAddress handles IPv6, including IPv4-mapped addresses", "[tci]") {
    REQUIRE(IsLocalNetworkAddress(QHostAddress(QString("::1"))));
    REQUIRE(IsLocalNetworkAddress(QHostAddress(QString("fe80::1"))));
    REQUIRE(IsLocalNetworkAddress(QHostAddress(QString("fd12:3456:789a::1"))));
    REQUIRE(IsLocalNetworkAddress(QHostAddress(QString("fc00::1"))));
    REQUIRE_FALSE(IsLocalNetworkAddress(QHostAddress(QString("2001:4860:4860::8888"))));
    REQUIRE_FALSE(IsLocalNetworkAddress(QHostAddress(QString("fec0::1")))); // deprecated site-local, not link-local
    // A dual-stack socket reports an IPv4 client as ::ffff:a.b.c.d - judged by its real IPv4 address.
    REQUIRE(IsLocalNetworkAddress(QHostAddress(QString("::ffff:192.168.1.50"))));
    REQUIRE_FALSE(IsLocalNetworkAddress(QHostAddress(QString("::ffff:8.8.8.8"))));
}

TEST_CASE("IsLocalNetworkAddress rejects a null address", "[tci]") {
    REQUIRE_FALSE(IsLocalNetworkAddress(QHostAddress()));
}

TEST_CASE("TokenMatches requires an exact match and never matches an empty expected token", "[tci]") {
    REQUIRE(TokenMatches("abc123", "abc123"));
    REQUIRE_FALSE(TokenMatches("abc124", "abc123"));
    REQUIRE_FALSE(TokenMatches("abc12", "abc123"));   // shorter guess
    REQUIRE_FALSE(TokenMatches("abc1234", "abc123")); // longer guess
    REQUIRE_FALSE(TokenMatches("", "abc123"));
    REQUIRE_FALSE(TokenMatches("abc123", ""));
    REQUIRE_FALSE(TokenMatches("", "")); // "no token configured" is not a match; callers gate on that separately
    REQUIRE_FALSE(TokenMatches("ABC123", "abc123")); // case sensitive
}

TEST_CASE("TokenFromUrl reads the token query parameter", "[tci]") {
    REQUIRE(TokenFromUrl(QUrl("ws://192.168.1.5:50001/?token=deadbeef")) == "deadbeef");
    REQUIRE(TokenFromUrl(QUrl("ws://host:50001/?a=1&token=abc%20def&b=2")) == "abc def");
    REQUIRE(TokenFromUrl(QUrl("ws://host:50001/")).isEmpty());
    REQUIRE(TokenFromUrl(QUrl("ws://host:50001/?other=1")).isEmpty());
    REQUIRE(TokenFromUrl(QUrl("ws://host:50001/?token=")).isEmpty());
}

TEST_CASE("GenerateAccessToken makes 32 hex characters that differ each time", "[tci]") {
    std::set<QString> seen;
    for (int i = 0; i < 50; i++) {
        const QString token = GenerateAccessToken();
        REQUIRE(token.size() == 32);
        for (const QChar c : token) REQUIRE(((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')));
        seen.insert(token);
    }
    REQUIRE(seen.size() == 50);
}

TEST_CASE("IsTailscaleAddress matches exactly Tailscale's 100.64.0.0/10 range", "[tci]") {
    for (const char* ip : {"100.64.0.1", "100.100.100.100", "100.127.255.254", "::ffff:100.101.5.9"})
        REQUIRE(IsTailscaleAddress(QHostAddress(QString(ip))));
    for (const char* ip : {"100.63.255.255", "100.128.0.1", "100.0.0.1", "99.64.0.1", "8.8.8.8", "192.168.1.5", "::1"})
        REQUIRE_FALSE(IsTailscaleAddress(QHostAddress(QString(ip))));
    REQUIRE_FALSE(IsTailscaleAddress(QHostAddress()));
}

TEST_CASE("JudgePeer: local peers always pass, Tailscale peers only when enabled AND a token is set", "[tci]") {
    const QHostAddress lan(QString("192.168.0.116"));
    const QHostAddress tailscale(QString("100.101.102.103"));
    const QHostAddress internet(QString("8.8.8.8"));

    // Local network: allowed whatever the settings.
    for (bool allow : {false, true})
        for (bool token : {false, true}) REQUIRE(JudgePeer(lan, allow, token) == PeerVerdict::Allowed);

    // Tailscale: refused by default, refused without a token, allowed only with both.
    REQUIRE(JudgePeer(tailscale, false, true) == PeerVerdict::OutsideLocalNetwork);
    REQUIRE(JudgePeer(tailscale, false, false) == PeerVerdict::OutsideLocalNetwork);
    REQUIRE(JudgePeer(tailscale, true, false) == PeerVerdict::TokenRequiredForRemote);
    REQUIRE(JudgePeer(tailscale, true, true) == PeerVerdict::Allowed);

    // The public internet is refused no matter what is switched on.
    for (bool allow : {false, true})
        for (bool token : {false, true}) REQUIRE(JudgePeer(internet, allow, token) == PeerVerdict::OutsideLocalNetwork);
    REQUIRE(JudgePeer(QHostAddress(), true, true) == PeerVerdict::OutsideLocalNetwork);
}