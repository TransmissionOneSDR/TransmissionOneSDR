#pragma once

#include <QDialog>
#include <QPointer>
#include <QStringList>

#include "hl2/midi/midi_controller.hpp"

class QPlainTextEdit;
class QSpinBox;
class QTabWidget;

namespace hl2::gui {

class MidiDevicePage;

/// The MIDI setup window, 2026-11-27 (user: MIDI to work the way Thetis does it): a tab for each controller, controls learned
/// by moving them, a command list that also shows the Thetis commands this app has no feature for, controller lights, named
/// mapping sets, Thetis .m2c import and export, and a view of the incoming messages.
class MidiSetupWindow : public QDialog {
public:
    MidiSetupWindow(hl2::midi::MidiController* midi, QStringList bandNames, QWidget* parent = nullptr);
    ~MidiSetupWindow() override;

    /// Rebuilds the tabs from the controllers present, chosen or mapped.
    void RefreshDevices();

protected:
    void hideEvent(QHideEvent* event) override;

private:
    [[nodiscard]] QStringList DeviceNames() const;
    void StopLearning();

    // At shutdown the controller goes before the Settings window and this one do, so it is not held as a plain pointer.
    QPointer<hl2::midi::MidiController> _midi;
    QStringList _bandNames;
    QTabWidget* _tabs = nullptr;
    QSpinBox* _perStepSpin = nullptr;
    QPlainTextEdit* _log = nullptr;
};

} // namespace hl2::gui
