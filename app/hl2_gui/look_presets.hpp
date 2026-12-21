#pragma once

// Look presets (9 December 2026, user request): one choice that sets the look of every window that has one. "Classic" is each window's
// original drawing; "Modern" is the recommended alternative for each. Windows read their look when they open, so a window that is open now
// shows the new look the next time it is opened.

#include <cstddef>

namespace hl2::gui {

enum class LookPreset { Classic, Modern };

/// Saves the preset's look for every window that has one; returns how many settings were written.
std::size_t ApplyLookPreset(LookPreset preset);

} // namespace hl2::gui
