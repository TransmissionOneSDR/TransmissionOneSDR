#pragma once

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QString>
#include <QStringList>
#include <QWidget>

#include "custom_gradient.hpp"

namespace hl2::gui {

class GradientStripWidget;

// Inline gradient editor box, 2026-09-03 - replaces the old combo-row +
// popup-dialog pattern (GradientEditorDialog) with a self-contained box
// embedded directly in the settings page: title, live strip, tick labels,
// button row. Layout modeled on a known-good reference implementation's own Appearance -> Gradients tab,
// which the user pointed at as the reference for "how i want the gradient
// setup boxes in our app" (2026-09-03 session, after the interrupted
// spectrum-fill-gradient investigation). One box per gradient-consuming
// surface.
class GradientBoxWidget : public QWidget {
    Q_OBJECT

public:
    enum class Mode {
        // Full inline editing against a real CustomGradientLibrary entry -
        // drag/add/recolor/delete stops, add/delete/rename whole gradients.
        Editable,
        // Combo-only: picks among a fixed set of named presets some
        // renderer resolves to colors internally (no CustomGradient backing
        // exists to edit - see the 2D waterfall's GPU shader, gradientPreset
        // uniform in opengl_spectrum_renderer.cpp). Shows a static preview
        // strip instead of a draggable one, no stop-editing controls.
        PresetPreviewOnly,
    };

    // initialId/initialPresetNameFallback resolve the STARTING selection
    // during construction itself (id checked first, name fallback used only
    // when id is empty/not found - same precedence the old external restore
    // code used) - see the .cpp's own remarks on why this matters: a box
    // constructed already showing its real final gradient (SetGradient
    // called exactly once, before the widget is ever shown) turned out to
    // render correctly, while the old two-step "construct blank, then
    // setCurrentIndex() from outside to restore" sequence (a second,
    // post-construction SetGradient call) was the one reliable pattern
    // behind 2026-09-03's flat-color rendering bug.
    GradientBoxWidget(const QString& title, const QStringList& builtinPresetNames, Mode mode,
        const QString& initialId, const QString& initialPresetNameFallback, QWidget* parent = nullptr);

    // Kept as a real QComboBox* so existing MainWindow-side wiring
    // (currentIndexChanged -> OnXGradientChanged, itemData()==library id
    // convention) needs no changes - only WHERE the combo lives changed.
    [[nodiscard]] QComboBox* PresetCombo() const { return _combo; }

    // Re-reads CustomGradientLibrary::Instance().Gradients() into the combo,
    // preserving the current selection where possible. Call after another
    // box's add/delete/rename changed the shared library (see
    // LibraryStructureChanged below).
    void RefreshFromLibrary();

    // Editable mode only: caps the strip (and its PEAK/MID/FLOOR labels) at stripWidth pixels and moves the
    // colour swatch / Delete Stop / Clear buttons to the right of the strip, level with it. Default layout otherwise.
    void UseCompactLayout(int stripWidth);

signals:
    // A stop was added/moved/recolored/deleted on the CURRENTLY selected
    // gradient (selection itself unchanged) - external code should re-apply
    // the freshly-edited resolved colors to whatever surface this box
    // drives, same as it already does on PresetCombo()'s currentIndexChanged.
    void GradientEdited();
    // A whole gradient was added, deleted, or renamed - other boxes sharing
    // the same library should RefreshFromLibrary() too.
    void LibraryStructureChanged();

private slots:
    void OnComboSelectionChanged();
    void OnRenameClicked();
    void OnAddClicked();
    void OnDeleteClicked();
    void OnStripSelectionChanged();
    void OnStripGradientChanged();
    void OnSwatchClicked();
    void OnDeleteStopClicked();
    void OnClearClicked();

private:
    void PopulateCombo(const QString& preferredId = QString());
    void UpdateEditControlsEnabled();
    void UpdatePreviewOnlyStrip();

    Mode _mode;
    QStringList _builtinPresetNames;

    QComboBox* _combo = nullptr;
    QPushButton* _addButton = nullptr;
    QPushButton* _renameButton = nullptr;
    QPushButton* _deleteButton = nullptr;
    GradientStripWidget* _strip = nullptr;   // Editable mode only
    QLabel* _previewOnlyStrip = nullptr;     // PresetPreviewOnly mode only
    QLabel* _builtinHint = nullptr;          // Editable mode only - shown when a non-editable builtin preset is selected
    QPushButton* _swatchButton = nullptr;
    QPushButton* _deleteStopButton = nullptr;
    QPushButton* _clearButton = nullptr;
    QWidget* _stripHolder = nullptr;         // Editable mode only - strip + tick labels
    QHBoxLayout* _headerRow = nullptr;       // title row (combo + add/rename/delete live here by default)
    QHBoxLayout* _stripRow = nullptr;        // Editable mode only - holds _stripHolder (and the buttons in compact layout)
    QHBoxLayout* _buttonRow = nullptr;       // Editable mode only - swatch / Delete Stop / Clear

    QString _currentGradientId; // empty when a builtin preset (or nothing) is selected
};

} // namespace hl2::gui
