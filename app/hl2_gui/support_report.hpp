#pragma once

#include <QString>
#include <QStringList>

// Help menu support (2026-09-25): the pure, QtCore-only parts - finding the shipped guide PDFs, and building / cleaning the text of
// the diagnostic report the operator can save and send with a bug report. No widgets here, so they are unit-tested.
namespace hl2::gui {

/// Looks for `fileName` (a shipped document) next to the program: <exe>/../docs, <exe>/docs, and - for a build tree - any parent
/// folder's docs/public. Returns the full path of the first that exists, or an empty string.
[[nodiscard]] QString FindShippedDocument(const QString& fileName, const QString& applicationDir);

/// One line of a log, made safe to share: quoted text (what stations said on the air) is replaced with "...", IPv4 addresses and
/// e-mail addresses are masked, and a user's Windows account name in a path is replaced.
[[nodiscard]] QString SanitizeLogLine(const QString& line);

struct DiagnosticInfo {
    QString appVersion;
    QString buildInfo;
    QString userDescription; ///< what the person sending the report wrote about the problem (kept as written; empty = none)
    QStringList facts;      ///< "Label: value" lines (system, graphics card, models, settings summary)
    QStringList logLines;   ///< already sanitised
};

/// The report as plain text.
[[nodiscard]] QString BuildDiagnosticReport(const DiagnosticInfo& info);

} // namespace hl2::gui
