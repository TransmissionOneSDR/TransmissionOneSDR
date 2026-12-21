#pragma once

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QString>


// Save/reload settings, 2026-08-14 (user: "any changes made to the
// settings save and reload") - shared by settings_window.cpp (TX/TX EQ/
// CFC/DEXP/RX EQ/RX/TCI tabs) and receiver_panel.cpp (RX1/RX2 AGC mode/
// Squelch/AM Squelch/Notch/NR/NR2/SNB - the panel controls that stayed on
// ReceiverPanel itself rather than moving into SettingsWindow, see
// ReceiverPanel::BuildUiRx1's own 2026-08-13 remarks on that split). Two
// call sites needing the identical restore-then-persist pattern is what
// earned this its own header instead of staying a settings_window.cpp-
// local anonymous-namespace helper. PersistSlider added 2026-08-16 for
// RX1/RX2 AF volume (see MainWindow::_volumeSlider/_rx2VolumeSlider's own
// remarks) - same reasoning, just QSlider instead of QSpinBox.
//
// Read the persisted value (falling back to whatever hardcoded default
// the caller already set on the widget, so call sites don't need to
// repeat it), then write back on every future change. Call AFTER a
// control's own existing `connect(..., &MainWindow::OnXChanged)` line
// (not before) so restoring a persisted value correctly re-fires that
// existing handler once - harmless at BuildUi time (every OnXChanged
// handler already null-guards on `_tx`/`_rx` not existing yet), and
// exactly what's needed once a real session exists post-reconnect.
namespace hl2::gui {

inline void PersistCheck(QCheckBox* w, const QString& key) {
    QSettings settings;
    w->setChecked(settings.value(key, w->isChecked()).toBool());
    QObject::connect(w, &QCheckBox::toggled, w, [key](bool checked) { QSettings().setValue(key, checked); });
}

inline void PersistSpin(QSpinBox* w, const QString& key) {
    QSettings settings;
    w->setValue(settings.value(key, w->value()).toInt());
    QObject::connect(w, &QSpinBox::valueChanged, w, [key](int value) { QSettings().setValue(key, value); });
}

inline void PersistDoubleSpin(QDoubleSpinBox* w, const QString& key) {
    QSettings settings;
    w->setValue(settings.value(key, w->value()).toDouble());
    QObject::connect(w, &QDoubleSpinBox::valueChanged, w, [key](double value) { QSettings().setValue(key, value); });
}

inline void PersistLineEdit(QLineEdit* w, const QString& key) {
    QSettings settings;
    w->setText(settings.value(key, w->text()).toString());
    QObject::connect(w, &QLineEdit::textChanged, w, [key](const QString& text) { QSettings().setValue(key, text); });
}

inline void PersistSlider(QSlider* w, const QString& key) {
    QSettings settings;
    w->setValue(settings.value(key, w->value()).toInt());
    QObject::connect(w, &QSlider::valueChanged, w, [key](int value) { QSettings().setValue(key, value); });
}

// Persists the combo's own `itemData` (the real enum/int value each row
// carries), NOT the raw row index - robust to this app's own combos
// being reordered later, unlike an index-based save.
inline void PersistComboData(QComboBox* w, const QString& key) {
    QSettings settings;
    int saved = settings.value(key, w->currentData().toInt()).toInt();
    int idx = w->findData(saved);
    if (idx >= 0) w->setCurrentIndex(idx);
    QObject::connect(w, &QComboBox::currentIndexChanged, w, [w, key](int) { QSettings().setValue(key, w->currentData().toInt()); });
}

// Persists the combo's own displayed text rather than itemData - for combos
// (e.g. the Band pickers) that don't carry a stable itemData value and use
// their label as the identity instead. Same "call after connect" rule as
// PersistComboData applies, EXCEPT where the connected handler has other
// side effects (e.g. overwriting an already-restored value) that make a
// fired restore unsafe - check the handler first in that case.
inline void PersistComboText(QComboBox* w, const QString& key) {
    QSettings settings;
    QString saved = settings.value(key, w->currentText()).toString();
    int idx = w->findText(saved);
    if (idx >= 0) w->setCurrentIndex(idx);
    QObject::connect(w, &QComboBox::currentIndexChanged, w, [w, key](int) { QSettings().setValue(key, w->currentText()); });
}

} // namespace hl2::gui
