#include <catch2/catch_test_macros.hpp>

#include "update_check.hpp"

using namespace hl2::gui;

TEST_CASE("Version numbers compare as dotted numbers", "[gui][update]") {
    CHECK(CompareVersions("0.2.0", "0.1.0") == 1);
    CHECK(CompareVersions("v0.1.0", "0.1.0") == 0);
    CHECK(CompareVersions("0.1", "0.1.0") == 0);
    CHECK(CompareVersions("0.9.0", "0.10.0") == -1);   // numbers, not text
    CHECK(CompareVersions("1.0.0-beta", "1.0.0") == 0);
    CHECK(UpdateIsNewer("0.1.0", "v0.1.1"));
    CHECK_FALSE(UpdateIsNewer("0.1.0", "v0.1.0"));
    CHECK_FALSE(UpdateIsNewer("0.2.0", "v0.1.9"));
    CHECK_FALSE(UpdateIsNewer("0.1.0", "nightly"));    // not a version number
}

TEST_CASE("The repository name is checked before an address is made", "[gui][update]") {
    CHECK(IsValidRepoName("68CT080/Transmission-One-SDR"));
    CHECK_FALSE(IsValidRepoName(""));
    CHECK_FALSE(IsValidRepoName("justaname"));
    CHECK_FALSE(IsValidRepoName("a/b/c"));
    CHECK_FALSE(IsValidRepoName("a b/c"));
    CHECK_FALSE(IsValidRepoName("a/b?x=1"));
    CHECK(LatestReleaseApiUrl("me/app").toString() == "https://api.github.com/repos/me/app/releases/latest");
    CHECK(LatestReleaseApiUrl("bad").isEmpty());
}

TEST_CASE("The latest release answer is read, and a foreign page address is dropped", "[gui][update]") {
    const LatestRelease ok = ParseLatestRelease(R"({"tag_name":"v0.2.0","name":"Second","body":"Fixes","html_url":"https://github.com/me/app/releases/tag/v0.2.0"})");
    CHECK(ok.valid);
    CHECK(ok.tag == "v0.2.0");
    CHECK(ok.pageUrl == "https://github.com/me/app/releases/tag/v0.2.0");
    const LatestRelease foreign = ParseLatestRelease(R"({"tag_name":"v9","html_url":"https://evil.example/x"})");
    CHECK(foreign.valid);
    CHECK(foreign.pageUrl.isEmpty());
    CHECK_FALSE(ParseLatestRelease("not json").valid);
    CHECK_FALSE(ParseLatestRelease(R"({"message":"Not Found"})").valid);
    const QString longBody(5000, 'x');
    const QByteArray big = QByteArray("{\"tag_name\":\"v1\",\"body\":\"") + longBody.toUtf8() + "\"}";
    CHECK(ParseLatestRelease(big).notes.size() < 720);
}
