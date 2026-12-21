#pragma once

#include <QByteArray>
#include <QString>
#include <QUrl>

// Help > Check for updates (2026-12-21). One click asks GitHub which release is the latest and says whether it is newer than this program. It
// never checks by itself, and it never downloads or installs anything: a newer release only offers a link to its page.
// The program's version number (HL2_APP_VERSION) must be raised when a release is published, or a newer release can not be told apart from this one.
namespace hl2::gui {

/// The GitHub repository the checker asks, as "owner/name". Empty would make the menu item say it is not set up.
inline constexpr const char* kUpdateRepo = "transmission1sdr-debug/TransmissionOneSDR";

struct LatestRelease {
    bool valid = false;
    QString tag;       // for instance "v0.2.0"
    QString name;
    QString notes;     // the release text, shortened
    QString pageUrl;   // https://github.com/... only
};

/// True for "owner/name" made of letters, digits, '-', '_' and '.', nothing else.
[[nodiscard]] bool IsValidRepoName(const QString& repo);
/// The API address of the latest release of `repo`; empty when the name is not valid.
[[nodiscard]] QUrl LatestReleaseApiUrl(const QString& repo);
/// Reads the answer of GitHub's "latest release" call. A page address that is not on github.com is dropped, never opened.
[[nodiscard]] LatestRelease ParseLatestRelease(const QByteArray& json);
/// -1, 0 or 1 comparing dotted version numbers; a leading "v" is ignored, text after a number ("-beta") is ignored.
[[nodiscard]] int CompareVersions(const QString& a, const QString& b);
[[nodiscard]] bool UpdateIsNewer(const QString& currentVersion, const QString& latestTag);

}  // namespace hl2::gui
