#pragma once

#include <optional>
#include <vector>

#include <QString>
#include <QStringList>

// "What's new" notes (2026-10-23). The window shows the notes for versions the operator has not seen yet, once, on the first launch after an
// update; Help > What's new shows them all. The program version number is not used here: "seen" is a note revision that is raised by hand
// (add an entry at the START of WhatsNewHistory with the next number; the list is newest first) whenever there is something worth telling testers.
namespace hl2::gui {

struct WhatsNewEntry {
    int revision;
    QString title;
    QStringList items;
};

[[nodiscard]] const std::vector<WhatsNewEntry>& WhatsNewHistory();
[[nodiscard]] int LatestWhatsNewRevision();

/// Which notes to show at start-up. `seenRevision` is the stored value (0 = never stored); `firstRunCompleted` is whether the set-up wizard has been
/// finished or skipped before. Returns the revision after which entries are new (show entries with a greater revision), or nullopt for "show nothing".
/// A brand new install (nothing stored, wizard not yet done) shows nothing: the wizard is its welcome, and everything is new to it anyway.
[[nodiscard]] std::optional<int> WhatsNewSince(int seenRevision, bool firstRunCompleted, int latestRevision);

/// Rich text for the entries newer than `sinceRevision` (0 = all), newest first.
[[nodiscard]] QString WhatsNewHtml(int sinceRevision);

} // namespace hl2::gui
