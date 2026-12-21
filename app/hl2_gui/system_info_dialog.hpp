#pragma once

class QWidget;

namespace hl2::gui {

/// Help > System information (user, 2026-10-15): a panel listing the computer's hardware the way Windows' own System page does -
/// device, processor, memory, graphics, Windows version, displays - with a Copy button for support requests.
void ShowSystemInformation(QWidget* parent);

} // namespace hl2::gui
