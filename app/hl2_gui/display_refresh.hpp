#pragma once

#include <QGuiApplication>
#include <QScreen>
#include <QWidget>

#include <algorithm>
#include <cmath>

// Repaint interval, in ms, for animations that drive their own redraws (globe spin, map pulses): one frame of the screen the
// widget is on, so a 120 Hz monitor animates at 120 fps. Never slower than 60 fps (the old fixed 16 ms), never faster than
// 240 fps; a screen that reports no refresh rate counts as 60 Hz.
inline int FrameIntervalMs(const QWidget* widget = nullptr) {
    const QScreen* screen = widget && widget->screen() ? widget->screen() : QGuiApplication::primaryScreen();
    double hz = screen ? screen->refreshRate() : 60.0;
    if (!(hz >= 1.0)) hz = 60.0;
    hz = std::clamp(hz, 60.0, 240.0);
    return std::max(1, static_cast<int>(std::lround(1000.0 / hz)));
}
