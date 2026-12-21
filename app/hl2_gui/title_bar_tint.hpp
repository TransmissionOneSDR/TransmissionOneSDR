#pragma once

// Windows 11 draws the title bars of normal windows itself, so they cannot show a gradient. When the Floating Panel Background option is
// on, they are tinted with the gradient's top colour instead (the part of the gradient the title bar sits against), with light text, so
// they match the rest of the window. Off, or on an older Windows, they go back to the system colours. (User, 2026-10-11: "the title bars
// that are currently black apply the gradients to those also" - a flat tint was chosen over custom-drawn title bars.)

#include <QApplication>
#include <QColor>
#include <QEvent>
#include <QObject>
#include <QWidget>
#include <QWindow>
#include <algorithm>
#include <vector>

#include "theme.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

namespace hl2::gui {

/// The colour the title bars take while the option is on (the gradient's top stop mixed into the bar's usual #0e0f13), or an invalid
/// QColor while it is off.
inline QColor TitleBarTintColor() {
    const bool forced = qEnvironmentVariableIsSet("HL2_GRAB_PANELGRADIENT");
    if (!forced && !qApp->property("PanelGradientEnabled").toBool()) return {};
    std::vector<GradientStop> stops = PanelGradientStops();
    if (stops.empty()) return {};
    const GradientStop& top = *std::min_element(stops.begin(), stops.end(), [](const GradientStop& a, const GradientStop& b) { return a.offset < b.offset; });
    const double amount = std::clamp(forced ? 60 : qApp->property("PanelGradientOpacity").toInt(), 5, 100) / 100.0;
    return QColor(static_cast<int>(0x0e * (1.0 - amount) + top.r * amount), static_cast<int>(0x0f * (1.0 - amount) + top.g * amount),
                  static_cast<int>(0x13 * (1.0 - amount) + top.b * amount));
}

/// Applies (or clears) the tint on one top-level window. Safe on windows that are not created yet, or on systems without the setting.
inline void ApplyTitleBarTint(QWidget* window) {
#ifdef _WIN32
    if (!window || !window->isWindow() || window->windowFlags().testFlag(Qt::FramelessWindowHint)) return;
    QWindow* handle = window->windowHandle();
    if (!handle) return;
    using SetAttribute = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    static const SetAttribute setAttribute = [] {
        HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
        return dwm ? reinterpret_cast<SetAttribute>(GetProcAddress(dwm, "DwmSetWindowAttribute")) : nullptr;
    }();
    if (!setAttribute) return;
    constexpr DWORD kBorderColor = 34, kCaptionColor = 35, kTextColor = 36;   // Windows 11 22000+; ignored (error return) before that
    constexpr COLORREF kDefault = 0xFFFFFFFF;                                  // DWMWA_COLOR_DEFAULT
    const QColor tint = TitleBarTintColor();
    const auto colorRef = [](const QColor& c) { return static_cast<COLORREF>(c.red() | (c.green() << 8) | (c.blue() << 16)); };
    const COLORREF caption = tint.isValid() ? colorRef(tint) : kDefault;
    const COLORREF text = tint.isValid() ? colorRef(QColor(0xe8, 0xe8, 0xea)) : kDefault;
    const HWND hwnd = reinterpret_cast<HWND>(handle->winId());
    setAttribute(hwnd, kCaptionColor, &caption, sizeof(caption));
    setAttribute(hwnd, kBorderColor, &caption, sizeof(caption));
    setAttribute(hwnd, kTextColor, &text, sizeof(text));
#else
    Q_UNUSED(window);
#endif
}

/// Re-applies the tint to every open top-level window (call when the option, source or opacity changes).
inline void ReapplyTitleBarTints() {
    for (QWidget* window : QApplication::topLevelWidgets()) ApplyTitleBarTint(window);
}

/// Tints each window as it is first shown, so panels opened later pick it up. Install once.
class TitleBarTintFilter : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject* watched, QEvent* event) override {
        if (event->type() == QEvent::Show && watched->isWidgetType()) ApplyTitleBarTint(static_cast<QWidget*>(watched));
        return false;
    }
};

inline void InstallTitleBarTinting() {
    static TitleBarTintFilter* filter = nullptr;
    if (filter) return;
    filter = new TitleBarTintFilter(qApp);
    qApp->installEventFilter(filter);
}

} // namespace hl2::gui
