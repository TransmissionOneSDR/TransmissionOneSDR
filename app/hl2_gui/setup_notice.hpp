#pragma once

// A small window for work that has to finish before the program can open (2026-11-29): on a first start WDSP spends a
// while working out the fastest way to do its sums, and until then there was nothing to see but a bare console window.

#include <functional>

#include <QString>

namespace hl2::gui {

/// Runs `work` on another thread behind a notice that shows `status()` (asked a few times a second; may be empty), and
/// returns when the work is done. An exception from `work` is passed on.
void RunWithSetupNotice(const QString& title, const QString& explanation, const std::function<void()>& work,
                        const std::function<QString()>& status);

} // namespace hl2::gui
