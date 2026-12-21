#pragma once

#include <QString>

// Screen-reader support (2026-09-26): the QtCore-only naming rule. A control a screen reader (NVDA, JAWS, Narrator) would otherwise
// call just "button" or leave blank - an icon-only button, a spin box beside a picture, a slider - is given a name taken from the
// program's own explanatory text for it. The widget-walking code that applies it is accessibility_auto_namer.*.
namespace hl2::gui {

/// A short spoken name for a control: the first sentence of its explanatory text (`catalogText`, else `toolTip`), at most 70 characters
/// and cut at a word boundary; failing that its object name made readable ("_bandCombo" -> "Band combo"); failing that `fallback`
/// (a generic word for the kind of control, such as "Button").
[[nodiscard]] QString SuggestAccessibleName(const QString& catalogText, const QString& toolTip, const QString& objectName, const QString& fallback);

} // namespace hl2::gui
