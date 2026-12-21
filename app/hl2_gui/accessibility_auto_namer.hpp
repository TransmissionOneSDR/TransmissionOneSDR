#pragma once

class QApplication;

namespace hl2::gui {

/// Screen-reader support (2026-09-26). Call once, after the QApplication exists:
///  - gives every interactive control that a screen reader would otherwise leave nameless (icon-only buttons, spin boxes, sliders...) a name
///    taken from the program's own explanatory text (see accessibility_names.hpp). It only does this while a screen reader is running
///    (QAccessible::isActive), and names what is already on screen the moment one connects;
///  - makes the frequency display readable: name "Receiver frequency" and the value said as words ("7 point one nine five megahertz").
void InstallAccessibilitySupport(QApplication* app);

} // namespace hl2::gui
