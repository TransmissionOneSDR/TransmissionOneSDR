#pragma once

#include <QImage>
#include <QString>
#include <QStringList>

/// The QSL card pictures kept in a folder: finding them, reading them and matching one to a callsign. Shared by the QSL Cards window and the QSL Cards HUD item.
namespace hl2::gui::qsl {

/// Wildcards for every picture format Qt can read (not SVG / PDF, which are not scanned cards).
[[nodiscard]] QStringList ImageFilters();

/// The pictures in `folder` (and below it when `subfolders`), ordered 0 = by name, 1 = newest file first, 2 = shuffled.
[[nodiscard]] QStringList ListCards(const QString& folder, bool subfolders, int order);

/// Reads one card, turned upright when the file says it was taken sideways. A null image when it cannot be read.
[[nodiscard]] QImage LoadCard(const QString& path);

/// Upper case with every run of anything that is not a letter or digit as one space, so G4ABC/P, g4abc_p and G4ABC-P are all "G4ABC P".
[[nodiscard]] QString Normalised(const QString& text);

/// Whether the card's file name, or the folders it sits in below `folder`, mention `text`. With `wholeWord` the callsign has to stand on its own (G4ABC.jpg and
/// G4ABC_2024-03-15.png match G4ABC, G4ABCD.jpg does not); without it any part of the name matches, which is what typing in the find box wants.
[[nodiscard]] bool CardMatches(const QString& folder, const QString& path, const QString& text, bool wholeWord);

/// The part of a callsign that is the station itself: the longest piece between slashes (DL1ABC/P and F/DL1ABC are both DL1ABC), for a card filed without the suffix.
[[nodiscard]] QString BaseCall(const QString& call);

/// Whether the card's name carries this QSO date (YYYYMMDD), written as 20240315 or 2024-03-15 or 2024_03_15.
[[nodiscard]] bool CardMentionsDate(const QString& folder, const QString& path, const QString& qsoDate);

} // namespace hl2::gui::qsl
