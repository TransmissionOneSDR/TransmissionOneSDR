#pragma once

#include <QApplication>
#include <QRegularExpression>
#include <QSettings>
#include <algorithm>
#include <vector>

#include "custom_gradient.hpp"
#include <QBrush>
#include <QColor>
#include <QEvent>
#include <QLayout>
#include <QLinearGradient>
#include <QMainWindow>
#include <QObject>
#include <QScrollArea>
#include <QString>
#include <QTimer>
#include <QWidget>

// Theme, 2026-08-13 - superseded the 2026-08-03
// "colorful media app" per-category-accent theme (blue/coral/green/amber)
// now that CPP23 is the primary app and the explicit direction is a
// consistent near-black look with ONE accent color used everywhere
// something is "active" (checked buttons, active tab, slider fill/handle,
// section-title text) instead of one color per panel category.
// Real colors sampled directly from real running screenshots
// (Controls/TX Meters/main windows), not guessed: near-black window
// background, a slightly-lighter card fill, one accent color.
// Still one QSS string applied once per top-level window (setStyleSheet).
// Shared between MainWindow and every floating panel window (see
// docs/architecture.md for the full panel list).
//
// Accent color presets, 2026-09-13 (user: "can we add some themes to the
// app" -> "1" -> "a few alternate accent colors, keep the same near-black
// layout/style, just let you pick the accent color"). The accent was
// previously two hardcoded literals baked into the QSS template below
// (#db6833 primary, #f0915c light variant, used for hover/text-on-dark
// states) - kFluentStyleSheet is now BuildFluentStyleSheet(), which
// substitutes the CURRENT preset's colors into the exact same template via
// a plain string replace (the two literals never appear in this template
// for any OTHER purpose, confirmed by inspection, so this is safe and
// keeps every other color/rule byte-for-byte unchanged). The current
// preset is read from qApp->property("AccentColorPreset") - same
// live-property convention this app already uses for meter gradients/
// waterfall colors (e.g. MeterGradientPreset) - defaulting to "Orange"
// (the original, unchanged look) when unset, so every existing install
// looks exactly as it did before this feature. SettingsWindow's own
// accent combo box (BuildGuiTab) sets this property AND persists it AND
// re-applies BuildFluentStyleSheet() to every currently-open window - see
// MainWindow::ApplyAccentColorToAllWindows's own remarks (main_window.cpp)
// for that live-reapply mechanism. The ~11 other files that paint their
// own accent-colored elements directly (VFO display digits, meter
// needles, EQ curve, Smith chart, SWR sweep chart, DX cluster spot
// colors, stats charts, antenna analyzer, logbook, TX mic wizard) were
// converted to call AccentColor()/AccentLightColor() below instead of
// their own hardcoded QColor("#db6833")/QColor("#f0915c") literals, so a
// preset change is consistent across the WHOLE app, not just the shared
// QSS-styled controls.
//
// #dockTitleBar/#dockTitleLabel/#dockTitleButton below (2026-09-01) style
// RX1/RX2's own custom title bar (QDockWidget::setTitleBarWidget) - real
// QToolButton float/close buttons, not Qt's default QDockWidget::title
// subcontrol rendering, which this stylesheet's own custom border/padding
// on that subcontrol was found to silently suppress (a known Qt stylesheet
// gotcha: styling QDockWidget::title without ALSO explicitly styling
// ::close-button/::float-button leaves them laid out but invisible/
// unclickable-looking) - see Rx1Window/Rx2Window::BuildUi's own remarks.
namespace hl2::gui {

struct AccentPreset {
    const char* name;
    const char* primary; // fills/borders/active-state background
    const char* light;   // hover/text-on-dark/lighter accent variant
};

// Chosen for roughly similar brightness/saturation to the original Orange
// so no preset reads as noticeably dimmer/louder than the others against
// the same near-black background. Teal/Gold/Pink/Indigo/Lime added
// 2026-09-17 (user: "add more colours to choose from") alongside the RX1/
// RX2 per-window accent feature - same brightness/saturation matching as
// the original five, picked to be visually distinct from every existing
// preset (Indigo vs Blue/Purple, Teal vs Blue/Green, Lime vs Green,
// Gold vs Orange).
constexpr AccentPreset kAccentPresets[] = {
    {"Orange", "#db6833", "#f0915c"},
    {"Blue", "#3a7ca5", "#6fb1d9"},
    {"Green", "#4c9a63", "#7bc496"},
    {"Purple", "#8a5cc4", "#b48ee0"},
    {"Red", "#c9524a", "#e8837c"},
    {"Teal", "#2f8f83", "#6cc0b5"},
    {"Gold", "#b8963a", "#dfc178"},
    {"Pink", "#c14f8a", "#e186b3"},
    {"Indigo", "#5b6bc0", "#8f9bdc"},
    {"Lime", "#7a9a3a", "#a8c66e"},
};
constexpr int kAccentPresetCount = sizeof(kAccentPresets) / sizeof(kAccentPresets[0]);

/// Looks up a preset by name, falling back to the first entry (Orange) for
/// an empty/unrecognized name - shared by CurrentAccentPreset() (the global
/// preset) and every per-window override below (RX1/RX2's own independent
/// accent choice, 2026-09-17 - see AccentColor()/BuildFluentStyleSheet()'s
/// own remarks).
inline const AccentPreset& PresetByName(const QString& name) {
    for (const auto& p : kAccentPresets) {
        if (name == QString::fromLatin1(p.name)) return p;
    }
    return kAccentPresets[0];
}

/// Live current preset name - qApp->property("AccentColorPreset"), same
/// convention as this app's own MeterGradientPreset/etc. Defaults to
/// "Orange" (this app's original, unchanged look) when unset or unrecognized.
inline QString CurrentAccentPresetName() {
    QString name = qApp->property("AccentColorPreset").toString();
    for (const auto& p : kAccentPresets) {
        if (name == QString::fromLatin1(p.name)) return name;
    }
    return QStringLiteral("Orange");
}

inline const AccentPreset& CurrentAccentPreset() { return PresetByName(CurrentAccentPresetName()); }

/// Primary accent color - what every custom-painted widget that used to
/// hardcode QColor("#db6833") should call instead, so it follows the live
/// preset the same way the shared QSS does. `presetNameOverride`, 2026-09-17
/// (user: "add a tab so each rx has the choice of accent colours") - RX1/
/// RX2's own VfoDisplayWidget/MeterWidget instances pass their OWN
/// independently-chosen preset name here instead of following the app-wide
/// one; every other caller keeps passing nothing, which still reads the
/// global preset exactly as before this feature.
inline QColor AccentColor(const QString& presetNameOverride = QString()) {
    return QColor(QString::fromLatin1(
        (presetNameOverride.isEmpty() ? CurrentAccentPreset() : PresetByName(presetNameOverride)).primary));
}
/// Lighter accent variant - what every custom-painted widget that used to
/// hardcode QColor("#f0915c") should call instead. See AccentColor()'s own
/// remarks for `presetNameOverride`.
inline QColor AccentLightColor(const QString& presetNameOverride = QString()) {
    return QColor(QString::fromLatin1(
        (presetNameOverride.isEmpty() ? CurrentAccentPreset() : PresetByName(presetNameOverride)).light));
}

/// Per-band EQ identity color, 2026-09-18 (user: "look at the equalisers in
/// lyra sdr... i want something similar to what is used there, i do not
/// want a direct copy i want our own design and code" - after reviewing
/// that other project's own QML EqPanel, whose one genuinely useful idea HL2's own
/// EqCurveWidget/EqBandMeter lacked was per-band color identity, tying a
/// curve dot to its own meter/slider below so a 10-band row doesn't read
/// as identical dots you have to count across). Deliberately NOT a new
/// rainbow palette (that other project's own saturated 10-hue spread) - reuses this
/// file's own existing kAccentPresets instead, already curated for
/// "roughly similar brightness/saturation... no preset reads as
/// noticeably dimmer/louder than the others" against this app's same
/// near-black background (see that array's own remarks) - a real design
/// choice, not a shortcut: 10 presets for 10 bands is an exact fit, and
/// it keeps every band color already proven to work in this app's own
/// theme rather than inventing a fresh, unvetted set. Index wraps via
/// modulo for safety even though every current caller passes 0-9.
inline QColor EqBandColor(int bandIndex) {
    return QColor(QString::fromLatin1(kAccentPresets[((bandIndex % kAccentPresetCount) + kAccentPresetCount) % kAccentPresetCount].primary));
}
inline QColor EqBandLightColor(int bandIndex) {
    return QColor(QString::fromLatin1(kAccentPresets[((bandIndex % kAccentPresetCount) + kAccentPresetCount) % kAccentPresetCount].light));
}

/// Builds the shared stylesheet with the CURRENT accent preset substituted
/// in - call this (not a cached constant) everywhere a window applies this
/// theme, so a live preset change picks up correctly on next apply. See
/// this file's own top remarks for the substitution mechanism/safety.
/// `presetNameOverride` - see AccentColor()'s own remarks; RX1Window/
/// Rx2Window pass their own independently-chosen preset here.
/// The text size chosen in Settings > GUI as a percentage (2026-11-22, user: "in T2 we had the option to make the text in the panels and windows bigger or smaller, can we have that for T1").
/// Every `font-size: Npx` of the shared style sheet is scaled by it; 100 leaves the sheet as it is.
inline int UiTextScalePercent() { return std::clamp(QSettings().value("gui/textScalePercent", 100).toInt(), 70, 200); }
inline QString ScaleStyleSheetFontSizes(const QString& sheet, int percent) {
    if (percent == 100) return sheet;
    static const QRegularExpression pattern(QStringLiteral(R"(font-size:\s*(\d+)px)"));
    QString out;
    out.reserve(sheet.size() + 64);
    int last = 0;
    for (auto it = pattern.globalMatch(sheet); it.hasNext();) {
        const QRegularExpressionMatch m = it.next();
        out += sheet.mid(last, static_cast<int>(m.capturedStart()) - last);
        out += QStringLiteral("font-size: %1px").arg(std::max(7, (m.captured(1).toInt() * percent + 50) / 100));
        last = static_cast<int>(m.capturedEnd());
    }
    out += sheet.mid(last);
    return out;
}

/// The interface styles offered in Settings > GUI. "Flat" is the plain sheet below; each of the others is that sheet with a few rules
/// added after it, so sizes, padding and the accent colour stay as they are everywhere.
struct InterfaceStyle {
    const char* id;
    const char* name;
    const char* background;   // the window colour
};
inline constexpr InterfaceStyle kInterfaceStyles[] = {
    {"flat", "Flat", "#0b0c0f"}, {"soft", "Soft depth", "#0c0e13"}, {"rack", "Hardware rack", "#232527"}, {"outline", "Outline light", "#05070b"},
    {"taskbar", "Taskbar", "#202020"}};
inline QString CurrentInterfaceStyle() {
    // HL2_GRAB_STYLE=<id> (developer aid for screenshots): use that style for this run only, saving nothing.
    const QString id = qEnvironmentVariableIsSet("HL2_GRAB_STYLE") ? qEnvironmentVariable("HL2_GRAB_STYLE")
                                                                  : QSettings().value("gui/interfaceStyle", "flat").toString();
    for (const auto& style : kInterfaceStyles)
        if (id == QLatin1String(style.id)) return id;
    return QStringLiteral("flat");
}
/// The window colour of the chosen style, for the few places that paint it themselves.
inline QString InterfaceStyleBackground() {
    const QString id = CurrentInterfaceStyle();
    for (const auto& style : kInterfaceStyles)
        if (id == QLatin1String(style.id)) return QLatin1String(style.background);
    return QLatin1String(kInterfaceStyles[0].background);
}

/// The extra rules for a style; empty for "flat". #db6833 and #f0915c are the accent, swapped for the chosen colour afterwards.
inline QString InterfaceStyleRules(const QString& id) {
    if (id == "soft")
        return QStringLiteral(R"(
QGroupBox QLabel, QGroupBox QCheckBox, QGroupBox QRadioButton, QGroupBox QSlider { background: transparent; }
QWidget#topBar, QWidget#bottomBar, QMenuBar, QWidget#dockTitleBar { background: #141821; }
QPushButton, QToolButton#rowDropdown { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #2b303b, stop:1 #1b1f27); border: 1px solid #353b47; border-top-color: #485061; border-radius: 9px; }
QPushButton:hover, QToolButton#rowDropdown:hover { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #373e4b, stop:1 #222732); }
QPushButton:pressed, QToolButton#rowDropdown:pressed { background: #171b22; }
QPushButton:checked { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #f0915c, stop:1 #db6833); border-color: #f0915c; color: #120a05; }
QPushButton:disabled, QToolButton#rowDropdown:disabled { background: #13161c; border-color: #222732; color: #5a5a5e; }
QGroupBox { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #1b1f28, stop:1 #14171e); border: 1px solid #2a2f3a; border-top: 2px solid #db6833; }
QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox { background: #07090d; border-color: #2a2f3a; }
QSlider::handle:horizontal { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #f4f5f7, stop:1 #aab0bc); }
)");
    if (id == "rack")
        return QStringLiteral(R"(
QGroupBox QLabel, QGroupBox QCheckBox, QGroupBox QRadioButton, QGroupBox QSlider { background: transparent; }
QWidget#topBar, QWidget#bottomBar, QMenuBar, QWidget#dockTitleBar { background: #2c2e30; border-color: #111213; }
QPushButton, QToolButton#rowDropdown { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #4a4d50, stop:1 #2f3234); border: 1px solid #111213; border-top-color: #6a6e72; border-bottom: 2px solid #101112; border-radius: 3px; }
QPushButton:hover, QToolButton#rowDropdown:hover { background: qlineargradient(x1:0, y1:0, x2:0, y2:1, stop:0 #585c60, stop:1 #383b3e); }
QPushButton:pressed, QToolButton#rowDropdown:pressed { background: #292b2d; }
QPushButton:checked { background: #2a2620; border-color: #111213; border-bottom: 3px solid #db6833; color: #f0915c; }
QPushButton:disabled, QToolButton#rowDropdown:disabled { background: #282a2c; border-color: #17181a; color: #66696c; }
QPushButton#modeQuickButton { border-radius: 3px; }
QGroupBox { background: #2d3032; border: 1px solid #121314; border-top-color: #55595c; border-radius: 4px; }
QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox { background: #141516; border-color: #0e0f10; border-radius: 3px; }
QTabBar::tab { border-radius: 3px; }
QSlider::groove:horizontal { background: #0e0f10; }
QSlider::handle:horizontal { width: 10px; background: qlineargradient(x1:0, y1:0, x2:1, y2:0, stop:0 #777b7f, stop:0.5 #e4e6e8, stop:1 #777b7f); border-radius: 2px; }
)");
    if (id == "outline")
        return QStringLiteral(R"(
QGroupBox QLabel, QGroupBox QCheckBox, QGroupBox QRadioButton, QGroupBox QSlider { background: transparent; }
QWidget#topBar, QWidget#bottomBar, QMenuBar, QWidget#dockTitleBar { background: #080d14; border-color: #173044; }
QPushButton, QToolButton#rowDropdown { background: transparent; border: 1px solid #2c4356; border-radius: 11px; }
QPushButton:hover, QToolButton#rowDropdown:hover { border-color: #db6833; background: #0d1620; }
QPushButton:pressed, QToolButton#rowDropdown:pressed { background: #132231; }
QPushButton:checked { background: #132231; border: 2px solid #db6833; color: #ffffff; }
QPushButton:disabled, QToolButton#rowDropdown:disabled { background: transparent; border-color: #15212c; color: #4d5560; }
QPushButton#modeQuickButton { border-radius: 10px; }
QGroupBox { background: #080d14; border: 1px solid #173044; border-left: 3px solid #db6833; border-radius: 6px; }
QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox { background: #05070b; border-color: #2c4356; border-radius: 10px; }
QSlider::handle:horizontal { width: 12px; height: 12px; margin: -6px 0; background: #05070b; border: 2px solid #f0915c; border-radius: 8px; }
)");
    if (id == "taskbar")   // after the Windows 11 taskbar (user, 2026-12-16): flat and compact, an accent line under what is on
        return QStringLiteral(R"(
QGroupBox QLabel, QGroupBox QCheckBox, QGroupBox QRadioButton, QGroupBox QSlider { background: transparent; }
QWidget#topBar, QWidget#bottomBar, QMenuBar, QWidget#dockTitleBar { background: #1c1d21; border-color: #2a2c31; }
QPushButton, QToolButton#rowDropdown { background: rgba(255, 255, 255, 12); border: none; border-bottom: 2px solid transparent; border-radius: 4px; padding: 4px 10px; }
QPushButton:hover, QToolButton#rowDropdown:hover { background: rgba(255, 255, 255, 26); }
QPushButton:pressed, QToolButton#rowDropdown:pressed { background: rgba(255, 255, 255, 8); }
QPushButton:checked { background: rgba(255, 255, 255, 30); border-bottom: 2px solid #db6833; color: #ffffff; }
QPushButton:disabled, QToolButton#rowDropdown:disabled { background: rgba(255, 255, 255, 5); }
/* The receiver rows are bare, like the taskbar itself; dialogs and panels keep the faint fill above so their buttons look like buttons. */
QDockWidget#rx1Dock QPushButton, QDockWidget#rx2Dock QPushButton, QPushButton#modeQuickButton, QToolButton#rowDropdown { background: transparent; border-radius: 4px; }
QDockWidget#rx1Dock QPushButton:hover, QDockWidget#rx2Dock QPushButton:hover, QPushButton#modeQuickButton:hover, QToolButton#rowDropdown:hover { background: rgba(255, 255, 255, 22); }
QDockWidget#rx1Dock QPushButton:checked, QDockWidget#rx2Dock QPushButton:checked, QPushButton#modeQuickButton:checked { background: rgba(255, 255, 255, 30); border-bottom: 2px solid #db6833; color: #ffffff; }
/* Buttons moved onto the spectrum need a fill of their own to be read over the trace. */
QDockWidget#rx1Dock QWidget[onSpectrum="true"] QPushButton, QDockWidget#rx2Dock QWidget[onSpectrum="true"] QPushButton, QDockWidget#rx1Dock QWidget[onSpectrum="true"] QToolButton#rowDropdown, QDockWidget#rx2Dock QWidget[onSpectrum="true"] QToolButton#rowDropdown { background: #1a1c21; }
QDockWidget#rx1Dock QWidget[onSpectrum="true"] QPushButton:hover, QDockWidget#rx2Dock QWidget[onSpectrum="true"] QPushButton:hover, QDockWidget#rx1Dock QWidget[onSpectrum="true"] QToolButton#rowDropdown:hover, QDockWidget#rx2Dock QWidget[onSpectrum="true"] QToolButton#rowDropdown:hover { background: #2a2c31; }
QDockWidget#rx1Dock QWidget[onSpectrum="true"] QPushButton:checked, QDockWidget#rx2Dock QWidget[onSpectrum="true"] QPushButton:checked { background: #34363c; }
/* The Touch Console keeps its large solid tiles. */
QWidget#touchConsole QPushButton { background: #1a1c21; border: 1px solid #26282d; border-radius: 4px; }
QWidget#touchConsole QPushButton:checked { background: #db6833; border-color: #db6833; color: #1a0f08; }
/* Corners as Windows 11 draws them inside a window: 4 px (user, 2026-12-16). */
QGroupBox, QTabWidget::pane, QTableWidget, QProgressBar, QToolTip, QCheckBox::indicator, QWidget#weatherPopup { border-radius: 4px; }
QProgressBar::chunk { border-radius: 3px; }
QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox { border-radius: 4px; padding: 3px 6px; }
QTabBar::tab { border-radius: 4px; padding: 5px 12px; border-bottom: 2px solid transparent; }
QTabBar::tab:selected { background: rgba(255, 255, 255, 26); border-bottom: 2px solid #db6833; color: #ffffff; }
QMenu::item:selected { border-radius: 4px; }
)");
    return {};
}

/// The Taskbar style uses the neutral greys of Windows 11's dark theme (user, 2026-12-16) in place of the shared sheet's blue-black ones.
inline QString UseWindowsDarkGreys(QString sheet) {
    static constexpr const char* kGreys[][2] = {
        {"#0b0c0f", "#202020"}, {"#0e0f13", "#1c1c1c"}, {"#1c1d21", "#1c1c1c"}, {"#101114", "#2d2d2d"}, {"#131417", "#272727"},
        {"#15171b", "#2b2b2b"}, {"#17191d", "#2c2c2c"}, {"#1a1c21", "#2d2d2d"}, {"#1c1e23", "#2b2b2b"}, {"#1e2025", "#333333"},
        {"#212328", "#383838"}, {"#24262b", "#353535"}, {"#26282d", "#3a3a3a"}, {"#2a2c31", "#3a3a3a"}, {"#34363b", "#454545"},
        {"#34363c", "#454545"}};
    for (const auto& grey : kGreys) sheet.replace(QLatin1String(grey[0]), QLatin1String(grey[1]));
    return sheet;
}

/// The shared sheet in one interface style. The window colour is changed where it is first set: a "QWidget" rule added at the end
/// would also repaint menus, tool tips and tables, whose own rules are no more specific than it.
inline QString ApplyInterfaceStyle(QString sheet, const QString& id) {
    for (const auto& style : kInterfaceStyles)
        if (id == QLatin1String(style.id))
            sheet.replace(QStringLiteral("QWidget { background: %1;").arg(kInterfaceStyles[0].background),
                          QStringLiteral("QWidget { background: %1;").arg(style.background));
    return sheet + InterfaceStyleRules(id);
}

/// The main window's top bar, after the Windows 11 taskbar: flat controls, a highlight on hover and an accent line under the ones that are on.
/// Added after the interface style, so every style gets the same bar.
inline QString TopBarStyleRules() {
    return QStringLiteral(R"(
QWidget#barGroup, QWidget#topBar QLabel, QWidget#topBar QCheckBox, QWidget#topBar QSlider, QWidget#topBar QMenuBar { background: transparent; border: none; }
QWidget#topBar QMenuBar::item { padding: 4px 7px; border-radius: 4px; }
QWidget#topBar QMenuBar::item:selected { background: rgba(255, 255, 255, 24); }
QWidget#topBar QPushButton { background: transparent; border: none; border-bottom: 2px solid transparent; border-radius: 4px; padding: 3px 7px; }
QWidget#topBar QPushButton:hover { background: rgba(255, 255, 255, 18); }
QWidget#topBar QPushButton:pressed { background: rgba(255, 255, 255, 10); }
QWidget#topBar QPushButton:checked { background: rgba(255, 255, 255, 26); border-bottom: 2px solid #db6833; color: #ffffff; }
QWidget#topBar QPushButton:disabled { background: transparent; color: #5a5a5e; }
QWidget#topBar QPushButton#pttButton:checked { background: #d94f3f; border-bottom: 2px solid #ff6b57; color: #ffffff; }
QWidget#topBar QLineEdit, QWidget#topBar QComboBox, QWidget#topBar QSpinBox, QWidget#topBar QDoubleSpinBox { padding: 2px 5px; border-radius: 4px; }
QWidget#topBar QLabel#barClock { font-size: 12px; padding: 0 4px; }
)");
}

/// `hud` = for a HUD: they keep the look they had before the Taskbar style became the default (user, 2026-12-16).
inline QString BuildFluentStyleSheet(const QString& presetNameOverride = QString(), bool hud = false) {
    const QString style = hud && CurrentInterfaceStyle() == QLatin1String("taskbar") ? QStringLiteral("flat") : CurrentInterfaceStyle();
    QString sheet = QStringLiteral(R"(
QWidget { background: #0b0c0f; color: #e8e8ea; font-size: 14px; }
QWidget#topBar { background: #0e0f13; border-bottom: 1px solid #1e2025; }
QWidget#bottomBar { background: #0e0f13; border-top: 1px solid #1e2025; }
QMenuBar { background: #0e0f13; color: #e8e8ea; border-bottom: 1px solid #1e2025; font-size: 13px; padding: 0px; }
QMenuBar::item { background: transparent; padding: 1px 9px; }
QMenuBar::item:selected { background: #1a1c21; }
QMenu { background: #17191d; border: 1px solid #26282d; color: #e8e8ea; }
QMenu::item { padding: 7px 22px; }
QMenu::item:selected { background: #2a1a10; color: #f0915c; }
QDockWidget { color: #e8e8ea; }
QWidget#dockTitleBar { background: #0e0f13; border-bottom: 1px solid #1e2025; border-left: 3px solid #db6833; }
QLabel#dockTitleLabel { color: #f0915c; font-weight: 600; padding: 2px 4px; }
QToolButton#dockTitleButton { background: transparent; border: none; border-radius: 4px; padding: 4px; }
QToolButton#dockTitleButton:hover { background: #212328; }
QToolButton#dockTitleButton:pressed { background: #17191d; }
QGroupBox {
    background: #15171b;
    border: 1px solid #24262b;
    border-radius: 10px;
    margin-top: 26px;
    padding: 16px 12px 12px 12px;
    font-weight: 600;
}
QGroupBox::title {
    subcontrol-origin: margin;
    left: 10px;
    padding: 0 6px;
    color: #db6833;
}
QLabel#captionLabel { color: #9a9a9e; font-size: 12px; }
QLabel#sectionLabel { color: #db6833; font-weight: 600; }
QToolTip {
    background: #1c1e23;
    color: #c7c9d1;
    border: 1px solid #26282d;
    border-radius: 6px;
    padding: 4px 8px;
}
QPushButton {
    background: #1a1c21;
    border: 1px solid #26282d;
    border-radius: 8px;
    padding: 8px 18px;
}
QPushButton:hover { background: #212328; }
QPushButton:pressed { background: #17191d; }
QPushButton:checked { background: #db6833; border-color: #db6833; color: #1a0f08; }
QPushButton:disabled { color: #5a5a5e; background: #131417; border-color: #1e2025; }
QPushButton[antennaPort="true"]:checked:disabled { color: #f0915c; border: 2px solid #db6833; }
/* The drop-down buttons in the receiver's button row (NR Group, Squelch) look like the other buttons; their text has its own arrow. */
QToolButton#rowDropdown { background: #1a1c21; border: 1px solid #26282d; border-radius: 6px; padding: 4px 10px; }
QToolButton#rowDropdown:hover { background: #212328; }
QToolButton#rowDropdown:pressed { background: #17191d; }
QToolButton#rowDropdown:disabled { color: #5a5a5e; background: #131417; border-color: #1e2025; }
QToolButton#rowDropdown::menu-indicator { image: none; width: 0px; }
QPushButton#pttButton:checked { background: #d94f3f; border-color: #ff6b57; color: #ffffff; }
QPushButton#modeQuickButton { padding: 4px 8px; border-radius: 6px; font-size: 14px; }
QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox {
    background: #101114;
    border: 1px solid #26282d;
    border-radius: 8px;
    padding: 5px 8px;
    selection-background-color: #db6833;
}
QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus { border: 1px solid #db6833; }
QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled, QDoubleSpinBox:disabled { color: #5a5a5e; }
QCheckBox::indicator {
    width: 17px; height: 17px; border-radius: 5px;
    border: 1px solid #34363b; background: #101114;
}
QCheckBox::indicator:checked { background: #db6833; border-color: #db6833; }
QRadioButton::indicator {
    width: 17px; height: 17px; border-radius: 5px;
    border: 1px solid #34363b; background: #101114;
}
QRadioButton::indicator:checked { background: #db6833; border-color: #db6833; }
QProgressBar {
    background: #101114; border: 1px solid #26282d; border-radius: 8px;
    text-align: center; color: #f0f0f0; min-height: 18px;
}
QProgressBar::chunk {
    border-radius: 7px;
    background: qlineargradient(x1:0, y1:0, x2:1, y2:0,
        stop:0 #4caf7d, stop:0.55 #4caf7d, stop:0.75 #e0a030, stop:1 #d94f3f);
}
QSlider::groove:horizontal { height: 4px; background: #26282d; border-radius: 2px; }
QSlider::sub-page:horizontal { background: #db6833; border-radius: 2px; }
QSlider::handle:horizontal { width: 16px; height: 16px; margin: -6px 0; background: #f0915c; border-radius: 8px; }
QSlider::handle:horizontal:disabled { background: #4a4a4e; }
QTabWidget::pane { background: #15171b; border: 1px solid #24262b; border-radius: 10px; top: -1px; }
QTabBar::tab {
    background: transparent; color: #9a9a9e; padding: 7px 16px;
    margin-right: 4px; border-radius: 8px; font-weight: 600;
}
QTabBar::tab:selected { background: #db6833; color: #1a0f08; }
QTabBar::tab:hover:!selected { background: #1a1c21; color: #e8e8ea; }
QTableWidget {
    background: #101114; border: 1px solid #26282d; border-radius: 10px;
    gridline-color: #24262b;
}
QHeaderView::section { background: #17191d; border: none; padding: 6px; color: #db6833; font-weight: 600; }

/* Touch console, 2026-08-03 - larger tap targets throughout (this
   window has no nav rail/precision controls, so these overrides apply
   globally rather than by object name). */
QWidget#touchConsole QPushButton {
    min-height: 56px;
    font-size: 16px;
    border-radius: 10px;
}
QWidget#touchConsole QPushButton#pttTile {
    background: #3a1712;
    border-color: #6a3030;
    color: #ff8080;
    font-size: 20px;
    font-weight: 500;
}
QWidget#touchConsole QPushButton#pttTile:checked { background: #a02020; border-color: #ff4040; color: #ffffff; }
QWidget#touchConsole QLabel#bigFreqLabel { font-size: 34px; font-weight: 500; color: #f0915c; }
QWidget#touchConsole QSlider::groove:horizontal { height: 8px; border-radius: 4px; }
QWidget#touchConsole QSlider::handle:horizontal { width: 26px; height: 26px; margin: -9px 0; border-radius: 13px; }
)");
    sheet = ApplyInterfaceStyle(sheet, style);
    sheet += TopBarStyleRules();
    if (style == QLatin1String("taskbar")) sheet = UseWindowsDarkGreys(sheet);
    const AccentPreset& preset = presetNameOverride.isEmpty() ? CurrentAccentPreset() : PresetByName(presetNameOverride);
    sheet.replace(QStringLiteral("#db6833"), QString::fromLatin1(preset.primary));
    sheet.replace(QStringLiteral("#f0915c"), QString::fromLatin1(preset.light));
    return ScaleStyleSheetFontSizes(sheet, UiTextScalePercent());
}

/// Re-applies the current accent color to one top-level window: refreshes
/// its own QSS-driven styling AND forces every descendant widget to
/// repaint (needed for the custom-painted widgets - meters, VFO display,
/// EQ curve, Smith/SWR charts, etc. - that read AccentColor()/
/// AccentLightColor() directly at paint time rather than via QSS, and
/// otherwise wouldn't notice a preset change until their next unrelated
/// repaint). Safe to call with nullptr (a lazily-constructed window that
/// hasn't been opened yet) - it's a no-op, since that window will pick up
/// the current preset the first time it DOES construct and call
/// BuildFluentStyleSheet() itself. `presetNameOverride` - see
/// AccentColor()'s own remarks; used for RX1/RX2's own independent accent.
/// Their own custom-painted children (VfoDisplayWidget/MeterWidget) already
/// hold their OWN preset override set at construction time (see those
/// classes' own SetAccentPresetOverride remarks), so the child->update()
/// below repaints them correctly regardless of what's passed here - this
/// override only affects the QSS string this WINDOW itself applies.
inline QString MainWindowStyleSheet(const QString& presetName = QString());
inline void ReapplyThemeTo(QWidget* window, const QString& presetNameOverride = QString()) {
    if (!window) return;
    window->setStyleSheet(window->property("MainGradient").toBool() ? MainWindowStyleSheet(presetNameOverride) : BuildFluentStyleSheet(presetNameOverride, window->property("HudStyle").toBool()));
    window->update();
    for (QWidget* child : window->findChildren<QWidget*>()) child->update();
}
// Floating panels follow RX1's accent (2026-10-10, user: "have all floating panels use the default accent colour that rx1 uses even when
// the accent colour for rx1 gets changed"). MainWindow::ApplyRx1AccentColor keeps qApp's "PanelAccentPreset" property equal to RX1's choice;
// every floating panel (everything except the main window, Settings and RX2) builds its style sheet from it, and marks itself with
// MarkAsPanel so the custom-painted widgets inside it (EQ, charts, rotator dial) can ask AccentColorFor(this) instead of the global preset.
// Until RX1's preset has been set (very early startup) the panels fall back to the global preset.
inline QString PanelAccentPresetName() {
    const QString name = qApp->property("PanelAccentPreset").toString();
    for (const auto& p : kAccentPresets) {
        if (name == QString::fromLatin1(p.name)) return name;
    }
    return CurrentAccentPresetName();
}
// Floating panel background gradient (2026-10-11, user: "have the option to use the gradient fills that rx1 spectrum uses as backgrounds in
// the floating windows with an opacity"). Settings > Display > Appearance > "Floating Panel Background" keeps three qApp properties:
// PanelGradientEnabled (bool), PanelGradientSource (0 = RX1's spectrum fill gradient, 1 = RX1's spectrum background gradient) and
// PanelGradientOpacity (5..100). When on, every floating panel's window is painted with that gradient (top to bottom) blended into the
// normal dark background by the opacity, and the plain containers inside it are made transparent so it shows through; buttons, boxes,
// tables and edit fields keep their own solid colours on top of it.
inline std::vector<GradientStop> PanelGradientStops() {
    const bool background = (qEnvironmentVariableIsSet("HL2_GRAB_PANELGRADIENT") ? qEnvironmentVariableIntValue("HL2_GRAB_PANELGRADIENT") : qApp->property("PanelGradientSource").toInt()) == 1;
    const QString id = qApp->property(background ? "SpectrumBgGradientSelectedId" : "SpectrumGradientSelectedId").toString();
    if (!id.isEmpty()) {
        if (const CustomGradient* custom = CustomGradientLibrary::Instance().FindById(id)) return custom->stops;
    }
    QString preset = qApp->property(background ? "SpectrumBgPresetName" : "SpectrumGradientPreset").toString();
    if (preset.isEmpty()) preset = background ? "Black" : "Classic Green";
    return background ? BuiltinSpectrumBgGradientStops(preset) : BuiltinSpectrumGradientStops(preset);
}

/// The CSS gradient for the panel windows, or an empty string when the option is off.
inline QString PanelGradientCss(double baseR = 0x0b, double baseG = 0x0c, double baseB = 0x0f) {
    // HL2_GRAB_PANELGRADIENT=<0|1> (developer aid for screenshots): force the gradient on, with that source and 60% opacity, for this run only.
    const bool forced = qEnvironmentVariableIsSet("HL2_GRAB_PANELGRADIENT");
    if (!forced && !qApp->property("PanelGradientEnabled").toBool()) return {};
    std::vector<GradientStop> stops = PanelGradientStops();
    if (stops.size() < 2) return {};
    std::sort(stops.begin(), stops.end(), [](const GradientStop& a, const GradientStop& b) { return a.offset < b.offset; });
    const double amount = std::clamp(forced ? 60 : qApp->property("PanelGradientOpacity").toInt(), 5, 100) / 100.0;
    QString css = "qlineargradient(x1:0, y1:0, x2:0, y2:1";
    for (const GradientStop& s : stops) {
        const QColor mixed(static_cast<int>(baseR * (1.0 - amount) + s.r * amount), static_cast<int>(baseG * (1.0 - amount) + s.g * amount),
                           static_cast<int>(baseB * (1.0 - amount) + s.b * amount));
        css += QString(", stop:%1 %2").arg(std::clamp(s.offset, 0.0, 1.0), 0, 'f', 3).arg(mixed.name());
    }
    return css + ")";
}

/// A brush for custom-painted widgets: the same panel gradient (top to bottom over `rect`, mixed into `base` by the option's opacity) when the
/// Floating Panel Background option is on, otherwise just `base`. Mirrors PanelGradientCss, which does the same for style-sheet widgets.
inline QBrush PanelGradientBrush(const QRectF& rect, const QColor& base) {
    const bool forced = qEnvironmentVariableIsSet("HL2_GRAB_PANELGRADIENT");
    if (!forced && !qApp->property("PanelGradientEnabled").toBool()) return QBrush(base);
    std::vector<GradientStop> stops = PanelGradientStops();
    if (stops.size() < 2) return QBrush(base);
    std::sort(stops.begin(), stops.end(), [](const GradientStop& a, const GradientStop& b) { return a.offset < b.offset; });
    const double amount = std::clamp(forced ? 60 : qApp->property("PanelGradientOpacity").toInt(), 5, 100) / 100.0;
    QLinearGradient gradient(rect.topLeft(), rect.bottomLeft());
    for (const GradientStop& s : stops) {
        gradient.setColorAt(std::clamp(s.offset, 0.0, 1.0), QColor(static_cast<int>(base.red() * (1.0 - amount) + s.r * amount),
                                                                   static_cast<int>(base.green() * (1.0 - amount) + s.g * amount),
                                                                   static_cast<int>(base.blue() * (1.0 - amount) + s.b * amount)));
    }
    return QBrush(gradient);
}

/// Turns a style sheet into its gradient-background form: plain containers go transparent, windows matching `selector` get the gradient,
/// and data tables / tab panes let it show behind their rows (headers keep a translucent dark band so the titles stay readable).
inline QString AddPanelGradient(QString sheet, const QString& gradient, const QString& selector, bool hud = false) {
    for (const auto& style : kInterfaceStyles)
        sheet.replace(QStringLiteral("QWidget { background: %1;").arg(style.background), QStringLiteral("QWidget { background: transparent;"));
    sheet += QStringLiteral("\n%1 { background: %2; }\n").arg(selector, gradient);
    // Dialogs and pop-ups are their own top-level windows that inherit this sheet: with the plain containers made transparent above they
    // would have nothing behind them, so they take the gradient (dialogs, message boxes) or a solid card colour (the weather pop-up).
    sheet += QStringLiteral("QDialog { background: %1; }\nQWidget#weatherPopup { background: #17191d; border: 1px solid #26282d; border-radius: 8px; }\n").arg(gradient);
    sheet += QStringLiteral(
        "QTableWidget, QTableView { background: transparent; }\n"
        "QTableWidget::item, QTableView::item { background: transparent; }\n"
        "QTableWidget::item:selected, QTableView::item:selected { background: rgba(255, 255, 255, 40); }\n"
        "QTableCornerButton::section { background: rgba(23, 25, 29, 140); border: none; }\n"
        "QHeaderView { background: transparent; }\n"
        "QHeaderView::section { background: rgba(23, 25, 29, 140); }\n"
        "QTabWidget::pane { background: transparent; }\n"
        // Settings pages: scroll areas and their content stay see-through, group boxes and lists become translucent cards over the gradient.
        "QScrollArea, QScrollArea > QWidget > QWidget, QStackedWidget { background: transparent; }\n"
        "QGroupBox { background: rgba(21, 23, 27, 135); }\n"
        "QListWidget, QListView, QTreeWidget, QTreeView { background: rgba(16, 17, 20, 120); }\n");
    // Drop-downs and the other controls: the same gradient, mixed a little darker than the window (each control's own base colour) so they
    // still read as controls. Combo and menu pop-ups are separate windows, so they get it directly.
    const QString field = PanelGradientCss(0x10, 0x11, 0x14);
    const QString popup = PanelGradientCss(0x17, 0x19, 0x1d);
    const QString bar = PanelGradientCss(0x0e, 0x0f, 0x13);
    sheet += QStringLiteral(
                 "QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox, QProgressBar { background: %1; }\n"
                 "QComboBox QAbstractItemView { background: %2; }\n"
                 "QMenu { background: %2; }\n"
                 "QMenuBar, QWidget#topBar, QWidget#bottomBar, QWidget#dockTitleBar { background: %3; }\n")
                 .arg(field, popup, bar);
    // Buttons, tooltips, tab hover, check boxes, slider tracks and table headers use it as well; the checked / pressed / disabled states
    // keep the accent and the muted colours, so state is still obvious.
    const QString button = PanelGradientCss(0x1a, 0x1c, 0x21);
    const QString hover = PanelGradientCss(0x21, 0x23, 0x28);
    const QString header = PanelGradientCss(0x17, 0x19, 0x1d);
    const QString tip = PanelGradientCss(0x1c, 0x1e, 0x23);
    const QString disabledButton = PanelGradientCss(0x13, 0x14, 0x17);
    sheet += QStringLiteral(
                 "QPushButton:!checked:enabled, QToolButton#rowDropdown:enabled { background: %1; }\n"
                 "QPushButton:disabled, QToolButton#rowDropdown:disabled { background: %6; }\n"
                 "QPushButton:hover:!checked:enabled, QToolButton#rowDropdown:hover:enabled { background: %2; }\n"
                 "QToolButton#dockTitleButton:hover { background: %2; }\n"
                 "QToolTip { background: %4; }\n"
                 "QTabBar::tab:hover:!selected { background: %2; }\n"
                 "QCheckBox::indicator:!checked, QRadioButton::indicator:!checked { background: %5; }\n"
                 "QSlider::groove:horizontal { background: %5; }\n"
                 "QHeaderView::section, QTableCornerButton::section { background: %3; }\n")
                 .arg(button, hover, header, tip, field, disabledButton);
    if (!hud && CurrentInterfaceStyle() == QLatin1String("taskbar"))
        sheet += QStringLiteral(
            "QPushButton:!checked:enabled, QToolButton#rowDropdown:enabled { background: rgba(255, 255, 255, 12); }\n"
            "QPushButton:disabled, QToolButton#rowDropdown:disabled { background: rgba(255, 255, 255, 5); }\n"
            "QPushButton:hover:!checked:enabled, QToolButton#rowDropdown:hover:enabled { background: rgba(255, 255, 255, 26); }\n");
    return sheet;
}

/// The style sheet for a floating panel: the shared theme in RX1's accent colour, plus the optional gradient background.
inline QString PanelStyleSheet(bool hud = false) {
    QString sheet = BuildFluentStyleSheet(PanelAccentPresetName(), hud);
    const QString gradient = PanelGradientCss();
    if (gradient.isEmpty()) return sheet;
    return AddPanelGradient(sheet, gradient, QStringLiteral("*[PanelAccent=\"true\"]"), hud);
}

/// The style sheet for the main window, Settings, RX1 and RX2 (`presetName` empty = the global accent): the same gradient when the
/// Floating Panel Background option is on (it applies app-wide), otherwise the plain theme.
/// Those windows mark themselves with the property MainGradient=true.
inline QString MainWindowStyleSheet(const QString& presetName) {
    QString sheet = BuildFluentStyleSheet(presetName);
    if (!qApp->property("PanelGradientEnabled").toBool() && !qEnvironmentVariableIsSet("HL2_GRAB_PANELGRADIENT")) return sheet;
    const QString gradient = PanelGradientCss();
    if (gradient.isEmpty()) return sheet;
    return AddPanelGradient(sheet, gradient, QStringLiteral("*[MainGradient=\"true\"]"));
}

/// Re-applies the panel style sheet (accent colour and gradient background) to a floating panel and repaints it.
inline void ReapplyPanelTheme(QWidget* window) {
    if (!window) return;
    window->setStyleSheet(PanelStyleSheet(window->property("HudStyle").toBool()));
    window->update();
    for (QWidget* child : window->findChildren<QWidget*>()) child->update();
}
/// Every floating panel (a QMainWindow marked with MarkAsPanel) gets the same thin border (user, 2026-10-16): when it is first shown,
/// the gap between the window edge and its contents is cut to 2 px. RX1 and RX2 are dock windows, never marked, so they keep theirs.
class ThinPanelBorder : public QObject {
public:
    explicit ThinPanelBorder(QMainWindow* window) : QObject(window) { window->installEventFilter(this); }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::Show && !_done) {
            _done = true;
            auto* window = qobject_cast<QMainWindow*>(watched);
            QWidget* central = window ? window->centralWidget() : nullptr;
            // Scroll-area panels (Stats, TX Mic Wizard, Translation, RX EQ Wizard) keep their layout on the scrolled widget.
            if (auto* scroll = qobject_cast<QScrollArea*>(central)) central = scroll->widget();
            if (central && central->layout()) {
                central->layout()->setContentsMargins(2, 2, 2, 2);
                // A content-height window (EnableAutoHeight sets this constraint) was sized before the margins shrank and would be
                // left with an empty strip at the bottom: refit it. Other windows keep the height they have (resizing them would
                // drift their remembered size at every launch).
                if (central->layout()->sizeConstraint() == QLayout::SetMinAndMaxSize) {
                    QTimer::singleShot(0, window, [window] { window->resize(window->width(), window->sizeHint().height()); });
                }
            }
        }
        return QObject::eventFilter(watched, event);
    }

private:
    bool _done = false;
};

inline void MarkAsPanel(QWidget* window) {
    if (!window) return;
    window->setProperty("PanelAccent", true);
    if (auto* mainWindow = qobject_cast<QMainWindow*>(window)) {
        if (!mainWindow->property("ThinPanelBorder").toBool()) { // (MarkAsPanel can be called more than once for a window)
            mainWindow->setProperty("ThinPanelBorder", true);
            new ThinPanelBorder(mainWindow);
        }
    }
}
/// The preset name a widget should paint with: RX1's when it lives in a floating panel, empty (= the global preset) otherwise.
inline QString AccentPresetNameFor(const QWidget* widget) {
    const QWidget* top = widget ? widget->window() : nullptr;
    return top && top->property("PanelAccent").toBool() ? PanelAccentPresetName() : QString();
}
inline QColor AccentColorFor(const QWidget* widget) { return AccentColor(AccentPresetNameFor(widget)); }
inline QColor AccentLightColorFor(const QWidget* widget) { return AccentLightColor(AccentPresetNameFor(widget)); }


} // namespace hl2::gui
