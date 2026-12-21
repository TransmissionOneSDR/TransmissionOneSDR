#pragma once

#include <array>
#include <optional>
#include <vector>

#include <QByteArray>
#include <QDateTime>
#include <QString>

// Reads what a Loupedeck CT profile puts on each control, from the ProfileInfo.json the Loupedeck software saves (2026-11-30).
// Read only. The file's format is not published, so everything here is defensive: whatever is missing or unfamiliar is left blank.
// Only the names the operator gave things and MIDI numbers are taken: never the parameters of other actions (web addresses,
// pasted text and the like could hold something private).
namespace hl2::gui {

/// A MIDI message a control sends: channel 0-15 (as the profile and T1 both number them), note or control change.
struct CtMidi {
    int channel = 0;
    bool note = false;
    int number = 0;
    bool operator==(const CtMidi&) const = default;
};

struct CtControl {
    QString name;           // empty = nothing assigned
    QString detail;         // e.g. "MIDI CC 3"
    int touchPage = -1;     // for a button that switches touch page: which one
    std::vector<CtMidi> midi;   // what it sends, if anything
    // How the CT draws it, from the icon file saved beside the profile. 0 = not saved (colours are 0xAARRGGBB).
    quint32 backColor = 0;
    quint32 textColor = 0;
    QString iconText;           // what is written on the button on the CT, e.g. "160"
    QString action;             // the saved action's own name, used to find its icon file
    [[nodiscard]] bool Assigned() const { return !name.isEmpty(); }
};

struct CtKnob {
    CtControl turn;
    CtControl press;
};

struct CtTouchPage {
    QString name;
    std::array<CtControl, 12> buttons;   // 4 across, 3 down, row by row
};

struct CtKnobPage {
    QString name;
    std::array<CtKnob, 6> knobs;         // left side top to bottom, then right side top to bottom
};

struct CtWheelPage {
    QString name;
    QString screen;                      // what the round screen shows
    CtControl turn;
    CtControl press;
};

struct CtLayout {
    QString profileName;
    std::vector<CtTouchPage> touchPages;
    std::vector<CtKnobPage> knobPages;
    std::vector<CtWheelPage> wheelPages;
    std::array<CtControl, 8> roundButtons;    // 1 to 8
    // Left group then right group, each row by row: circle, enter, Undo, Save, keyboard, Fn, then A, B, C, D, Fn, E.
    std::array<CtControl, 12> squareButtons;
};

/// Where on the CT a MIDI message comes from.
struct CtUse {
    enum class Area { Knob, Touch, Round, Square, Dial };
    Area area = Area::Touch;
    int page = 0;           // 0 for the round and square buttons, which have no pages
    int index = 0;          // which knob or button; 0 for the dial
    bool press = false;     // for a knob or the dial: pressed rather than turned
    QString where;          // in words, e.g. "Left knob 1 turn"
    QString name;
};

/// The control that sends this message. A control on a page now shown wins, then the buttons without pages, then the other
/// pages in order. nullopt if nothing in the profile sends it.
[[nodiscard]] std::optional<CtUse> FindCtMidi(const CtLayout& layout, const CtMidi& message, int touchPage, int knobPage, int wheelPage);

/// nullopt when the text is not a Loupedeck CT profile.
[[nodiscard]] std::optional<CtLayout> ParseCtProfile(const QByteArray& json);

/// Reads one saved button icon (an .ict file: JSON with a background colour and text items) into the control's colours and
/// label. Its pictures are not used. A file that is not understood changes nothing.
void ApplyCtIcon(const QByteArray& json, CtControl& control);
/// ApplyCtIcon for every control that has an icon file in `folder` (the profile's ActionIcons folder).
void LoadCtIcons(CtLayout& layout, const QString& folder);

struct CtProfileFile {
    QString path;
    QString name;
    QDateTime modified;
};

/// The folder the Loupedeck software keeps its CT profiles in, on this PC.
[[nodiscard]] QString DefaultCtProfileFolder();
/// The CT profiles under `folder` (<application>/Profiles/<id>/ProfileInfo.json), most recently changed first.
[[nodiscard]] std::vector<CtProfileFile> FindCtProfiles(const QString& folder);
/// nullopt if the file cannot be read, is implausibly large or is not a CT profile.
[[nodiscard]] std::optional<CtLayout> LoadCtProfile(const QString& path);

} // namespace hl2::gui
