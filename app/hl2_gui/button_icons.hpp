#pragma once

#include <QAbstractButton>
#include <QIcon>
#include <QString>

class QPalette;

// Button icons (2026-11-22, user: "we added an icon pack to T2, can we do the same for T1"): the main action buttons in the top bar (Connect / Disconnect, PTT, TUNE, 2-Tone) can be plain
// text (style 0), icon tiles (1) or an icon with a short label (2), chosen in Settings > GUI. Like the navigation icons (nav_icons.hpp) the icons are drawn with QPainter: no icon files and
// no extra Qt module. The same look as Transmission Two SDR's taskbar buttons.
namespace hl2::gui {

/// Which artwork the icons use: the program's own drawn set, or the imported Lucide set (https://lucide.dev, ISC licence).
enum class IconPack { Drawn = 0, Lucide = 1 };

/// `name`: "plug", "plug-off", "mic", "antenna", "two-tone". An unknown name gives an empty icon. `coloured`: the icon has its own colour (green Connect, red PTT, amber TUNE, blue 2-Tone,
/// a muted red for Disconnect) instead of the button's text colour. The two-argument form uses what Settings has chosen.
[[nodiscard]] QIcon ButtonIcon(const QString& name, const QPalette& palette, IconPack pack, bool coloured);
[[nodiscard]] QIcon ButtonIcon(const QString& name, const QPalette& palette);

/// Shows `button` in `style`: 0 = `fullText` only, 1 = the icon alone (the full text becomes the tooltip if there is none), 2 = the icon and `shortText`.
void StyleButton(QAbstractButton* button, const QString& iconName, const QString& fullText, const QString& shortText, int style);

/// The style chosen in Settings (0, 1 or 2), saved as gui/buttonStyle.
[[nodiscard]] int ButtonStyle();
void SetButtonStyle(int style);

/// The icon pack and the coloured-icons switch chosen in Settings > GUI (saved as gui/buttonIconPack and gui/buttonIconsColoured).
[[nodiscard]] IconPack ButtonIconPack();
void SetButtonIconPack(IconPack pack);
[[nodiscard]] bool ButtonIconsColoured();
void SetButtonIconsColoured(bool coloured);

}  // namespace hl2::gui
