#pragma once

#include <QString>

#include <initializer_list>

class QAbstractSpinBox;
class QFormLayout;
class QWidget;

// Dial rows (2026-12-11, user: graphics like dials and level bars in the noise reduction settings, with our own icons): one setting per row as
// icon and name, then a small dial, the usual value box and four level bars. The value box stays the control the program reads and saves; the
// dial and bars only follow it (and the dial sets it when dragged). The icons are drawn with QPainter, like button_icons.hpp.
namespace hl2::gui {

/// What sort of setting a row is: picks its icon and colour.
enum class ParamKind { Threshold, Strength, Gain, Time, Width, Count, Pitch };

/// Adds a dial row for `spin` to `form`, at row `atRow` (-1: at the end). A tooltip already on the spin box is copied to the name and dial.
void AddParamRow(QFormLayout* form, const QString& label, QAbstractSpinBox* spin, ParamKind kind, int atRow = -1);

struct ParamSpec {
    QAbstractSpinBox* spin;
    const char* label;
    const char* unit;   // the value box's new suffix (the name now says what the setting is)
    ParamKind kind;
};

/// Gives each of these value boxes a dial row, where the form row holding the first of them is now. Anything else in that row (a tick box, a
/// drop-down) stays, above the new rows. Does nothing if the first box is not in a form.
void ShowAsParamRows(std::initializer_list<ParamSpec> specs);

/// Every value box under `root` that is a form row of its own gets a dial, keeping its name and unit. Left alone: numbers a dial makes no
/// sense for (port numbers, hex bytes, sample rates, latitude and longitude, MHz limits), and everything inside `leaveOut` (a panel that
/// manages its own rows).
void ShowFormSpinsAsParamRows(QWidget* root, const QWidget* leaveOut = nullptr);

/// A small section heading above the row whose field is `beforeField` (null: at the end).
void AddParamHeading(QFormLayout* form, const QString& text, QWidget* beforeField = nullptr);

}  // namespace hl2::gui
