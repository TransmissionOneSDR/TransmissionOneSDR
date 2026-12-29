#include "gradient_box_widget.hpp"
#include "gradient_strip_widget.hpp"
#include "waterfall_3d_render_utils.hpp"

#include <algorithm>

#include <QColorDialog>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QVBoxLayout>

namespace hl2::gui {

namespace {

// Builds a qlineargradient CSS string from a real GradientStop list (used
// for the 3D Terrain presets, sourced from Waterfall3DBuiltinGradientStops -
// unlike the Meters/Spectrum branches below, no color literals are
// duplicated here). Waterfall3DBuiltinGradientStops's own convention is
// "offset 0.0 = peak, 1.0 = floor" (see its own remarks); this preview strip
// reads LOW->HIGH left-to-right (matching its "LOW"/"HIGH" tick labels), so
// each stop's CSS position is 1.0 - offset, same flip its real GL consumer
// (Waterfall3DGradientColor) already applies at its own lookup site.
QString StopsToPreviewCss(const std::vector<GradientStop>& stops) {
    auto flipped = stops;
    for (auto& s : flipped) s.offset = 1.0 - s.offset;
    std::sort(flipped.begin(), flipped.end(), [](const GradientStop& a, const GradientStop& b) { return a.offset < b.offset; });

    QStringList parts;
    for (const auto& s : flipped) {
        parts << QString("stop:%1 %2").arg(s.offset, 0, 'f', 4).arg(QColor(s.r, s.g, s.b).name());
    }
    return QString("background: qlineargradient(x1:0,y1:0,x2:1,y2:0, %1); border: 1px solid #3c3c41;")
        .arg(parts.join(", "));
}

// Static preview gradient for PresetPreviewOnly boxes (Waterfall, and as of
// 2026-09-04 Meters/Spectrum/3D Terrain too - see this file's own remarks on
// why those moved off the broken GradientStripWidget custom editor). Colors
// read directly from each preset's REAL rendering source, not guessed, per
// this project's "verify don't guess" standing rule: the Spectrum/Waterfall
// names come from the GPU compute shader's own GetSpectrumColor()
// (opengl_spectrum_renderer.cpp, gradientPreset 0-3); the Meters names come
// from MeterWidget's own gradient() (meter_widget.cpp) - reproduced here
// stop-for-stop rather than just the endpoints, since Classic VU/Dark
// Theme/Light Theme all hold their first color flat out to 0.55 before
// transitioning, which a straight 2-stop preview would misrepresent; the 3D
// Terrain names go through StopsToPreviewCss above instead of being
// duplicated here.
QString PreviewGradientCss(const QString& preset) {
    if (Waterfall3DBuiltinGradientNames().contains(preset)) {
        return StopsToPreviewCss(Waterfall3DBuiltinGradientStops(preset));
    } else if (preset == "Default") { // the CPU waterfall's built-in heat map (waterfall_widget.cpp BuildWaterfallPaletteLut)
        return "background: qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 #000000, stop:0.2 #0000b4, stop:0.4 #00c8c8, "
               "stop:0.6 #00dc00, stop:0.8 #dcdc00, stop:0.92 #dc0000, stop:1 #ffffff); "
               "border: 1px solid #3c3c41;";
    } else if (preset == "Blue") {
        return "background: qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 #3366CC, stop:0.5 #00B3FF, stop:1 #FFB300); "
               "border: 1px solid #3c3c41;";
    } else if (preset == "Fire") {
        return "background: qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 #800000, stop:0.5 #FF8000, stop:1 #FFFF00); "
               "border: 1px solid #3c3c41;";
    } else if (preset == "Purple") {
        return "background: qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 #4D0080, stop:0.5 #9933CC, stop:1 #FF80FF); "
               "border: 1px solid #3c3c41;";
    } else if (preset == "Dark Theme") {
        return "background: qlineargradient(x1:0,y1:0,x2:1,y2:0, "
               "stop:0 #00d4ff, stop:0.55 #00d4ff, stop:0.78 #ffff00, stop:1 #ff4444); "
               "border: 1px solid #3c3c41;";
    } else if (preset == "Light Theme") {
        return "background: qlineargradient(x1:0,y1:0,x2:1,y2:0, "
               "stop:0 #4169e1, stop:0.55 #4169e1, stop:0.78 #ffd700, stop:1 #ff8c00); "
               "border: 1px solid #3c3c41;";
    } else if (preset == "Monochrome") {
        return "background: qlineargradient(x1:0,y1:0,x2:1,y2:0, "
               "stop:0 #606060, stop:0.55 #808080, stop:0.78 #a0a0a0, stop:1 #d0d0d0); "
               "border: 1px solid #3c3c41;";
    } else if (preset == "Neon") {
        return "background: qlineargradient(x1:0,y1:0,x2:1,y2:0, "
               "stop:0 #39ff14, stop:0.55 #39ff14, stop:0.78 #fff01f, stop:1 #ff1744); "
               "border: 1px solid #3c3c41;";
    } else if (preset == "Tron") {
        return "background: qlineargradient(x1:0,y1:0,x2:1,y2:0, "
               "stop:0 #18e7ff, stop:0.55 #b8fbff, stop:0.78 #ff9f1c, stop:1 #ff2a1a); "
               "border: 1px solid #3c3c41;";
    } else if (preset == "Classic VU") {
        return "background: qlineargradient(x1:0,y1:0,x2:1,y2:0, "
               "stop:0 #4caf7d, stop:0.55 #4caf7d, stop:0.78 #e0a030, stop:1 #d94f3f); "
               "border: 1px solid #3c3c41;";
    } else { // Classic Green (Spectrum/Waterfall default/fallback)
        return "background: qlineargradient(x1:0,y1:0,x2:1,y2:0, stop:0 #3CCD7D, stop:0.5 #E0A030, stop:1 #D94F3F); "
               "border: 1px solid #3c3c41;";
    }
}

QLabel* MakeTickLabel(const QString& text, QWidget* parent) {
    auto* label = new QLabel(text, parent);
    label->setStyleSheet("color: #aaaaaa; font-size: 10px;");
    return label;
}

} // namespace

GradientBoxWidget::GradientBoxWidget(const QString& title, const QStringList& builtinPresetNames, Mode mode,
    const QString& initialId, const QString& initialPresetNameFallback, QWidget* parent)
    : QWidget(parent), _mode(mode), _builtinPresetNames(builtinPresetNames) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 10, 0, 10);
    layout->setSpacing(8);

    auto* headerRow = new QHBoxLayout();
    _headerRow = headerRow;
    auto* titleLabel = new QLabel(title, this);
    titleLabel->setStyleSheet("font-weight: bold;");
    layout->addWidget(titleLabel);

    _combo = new QComboBox(this);
    _combo->setMinimumWidth(150);
    headerRow->addWidget(_combo);

    if (_mode == Mode::Editable) {
        _addButton = new QPushButton("Add", this);
        _addButton->setMinimumWidth(64);
        _renameButton = new QPushButton("Rename", this);
        _renameButton->setMinimumWidth(64);
        _deleteButton = new QPushButton("Delete", this);
        _deleteButton->setMinimumWidth(64);
        headerRow->setSpacing(10);
        headerRow->addWidget(_addButton);
        headerRow->addWidget(_renameButton);
        headerRow->addWidget(_deleteButton);
    }
    headerRow->addStretch();
    layout->addLayout(headerRow);

    if (_mode == Mode::Editable) {
        _strip = new GradientStripWidget(this);
        // Strip + tick labels live in a holder widget beside a row, so UseCompactLayout() can narrow them and put
        // the buttons to their right without touching how the other gradient boxes look by default.
        _stripHolder = new QWidget(this);
        auto* stripColumn = new QVBoxLayout(_stripHolder);
        stripColumn->setContentsMargins(0, 0, 0, 0);
        stripColumn->addWidget(_strip);
        _stripRow = new QHBoxLayout();
        _stripRow->addWidget(_stripHolder);
        layout->addLayout(_stripRow);

        auto* tickRow = new QHBoxLayout();
        tickRow->addWidget(MakeTickLabel("PEAK", this));
        tickRow->addStretch();
        tickRow->addWidget(MakeTickLabel("MID", this));
        tickRow->addStretch();
        tickRow->addWidget(MakeTickLabel("FLOOR", this));
        stripColumn->addLayout(tickRow);

        _builtinHint = new QLabel(
            "Built-in preset - not directly editable. Click Add to create a custom, editable copy.", this);
        _builtinHint->setWordWrap(true);
        _builtinHint->setStyleSheet("color: #cccccc; font-size: 12px;");
        _builtinHint->setVisible(false);
        layout->addWidget(_builtinHint);

        auto* buttonRow = new QHBoxLayout();
        _swatchButton = new QPushButton(this);
        _swatchButton->setFixedSize(28, 22);
        _deleteStopButton = new QPushButton("Delete Stop", this);
        _clearButton = new QPushButton("Clear", this);
        buttonRow->addWidget(_swatchButton);
        buttonRow->addWidget(_deleteStopButton);
        buttonRow->addWidget(_clearButton);
        buttonRow->addStretch();
        _buttonRow = buttonRow;
        layout->addLayout(buttonRow);

        connect(_strip, &GradientStripWidget::SelectionChanged, this, &GradientBoxWidget::OnStripSelectionChanged);
        connect(_strip, &GradientStripWidget::GradientChanged, this, &GradientBoxWidget::OnStripGradientChanged);
        connect(_addButton, &QPushButton::clicked, this, &GradientBoxWidget::OnAddClicked);
        connect(_renameButton, &QPushButton::clicked, this, &GradientBoxWidget::OnRenameClicked);
        connect(_deleteButton, &QPushButton::clicked, this, &GradientBoxWidget::OnDeleteClicked);
        connect(_swatchButton, &QPushButton::clicked, this, &GradientBoxWidget::OnSwatchClicked);
        connect(_deleteStopButton, &QPushButton::clicked, this, &GradientBoxWidget::OnDeleteStopClicked);
        connect(_clearButton, &QPushButton::clicked, this, &GradientBoxWidget::OnClearClicked);
    } else {
        _previewOnlyStrip = new QLabel(this);
        _previewOnlyStrip->setMinimumHeight(40);
        layout->addWidget(_previewOnlyStrip);

        auto* tickRow = new QHBoxLayout();
        tickRow->addWidget(MakeTickLabel("LOW", this));
        tickRow->addStretch();
        tickRow->addWidget(MakeTickLabel("HIGH", this));
        layout->addLayout(tickRow);
    }

    connect(_combo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &GradientBoxWidget::OnComboSelectionChanged);

    // Resolve the REAL starting selection before this widget is ever shown
    // or painted, so OnComboSelectionChanged() (and the SetGradient() call
    // inside it) only ever fires ONCE, with the true final gradient - not
    // once blank-at-construction and then again from external restore code
    // right after. See this class's own header remarks for why that
    // distinction turned out to matter.
    PopulateCombo();
    _combo->blockSignals(true);
    if (!initialId.isEmpty()) {
        int idx = _combo->findData(initialId);
        if (idx >= 0) _combo->setCurrentIndex(idx);
    } else if (!initialPresetNameFallback.isEmpty()) {
        int idx = _combo->findText(initialPresetNameFallback);
        if (idx >= 0) _combo->setCurrentIndex(idx);
    }
    _combo->blockSignals(false);
    OnComboSelectionChanged();
}

void GradientBoxWidget::UseCompactLayout(int stripWidth) {
    if (_mode == Mode::PresetPreviewOnly) { // no buttons to move: just cap the whole box (title, picker and strip)
        setMaximumWidth(stripWidth); // strip is then exactly as wide as the editable boxes' strips
        return;
    }
    if (!_stripHolder) return;
    // Narrower strip only (2026-10-10, user: "some of the options for the gradients are cut off"). The swatch / Delete Stop / Clear buttons and
    // the preset picker used to be moved to the right of the strip, which made the box about twice as wide as the 420 pixel cap the Settings
    // page then put on it, so the picker and buttons were clipped. They now stay in their own rows under the strip, and the box is capped at
    // its natural width instead of a fixed number.
    _stripHolder->setMaximumWidth(stripWidth);
    setMaximumWidth(std::max(stripWidth + 30, sizeHint().width()));
}

void GradientBoxWidget::PopulateCombo(const QString& preferredId) {
    // blockSignals, not the _suppressEdits flag pattern the old dialog's
    // RGB/hex fields used - clear()/addItem() can each fire
    // currentIndexChanged with a transient intermediate index, and this
    // combo is externally wired straight to a MainWindow OnXGradientChanged
    // slot that persists to QSettings - letting those transient fires
    // through would spam-write bogus intermediate selections.
    _combo->blockSignals(true);
    QString keepId = preferredId.isEmpty() ? _combo->currentData().toString() : preferredId;
    _combo->clear();
    for (const auto& name : _builtinPresetNames) _combo->addItem(name);
    if (_mode == Mode::Editable) {
        for (const auto& g : CustomGradientLibrary::Instance().Gradients()) {
            _combo->addItem(g.name, g.id);
        }
    }
    if (!keepId.isEmpty()) {
        for (int i = 0; i < _combo->count(); ++i) {
            if (_combo->itemData(i).toString() == keepId) { _combo->setCurrentIndex(i); break; }
        }
    }
    _combo->blockSignals(false);
}

void GradientBoxWidget::RefreshFromLibrary() {
    PopulateCombo();
    OnComboSelectionChanged();
}

void GradientBoxWidget::OnComboSelectionChanged() {
    _currentGradientId = _combo->currentData().toString();

    if (_mode == Mode::PresetPreviewOnly) {
        UpdatePreviewOnlyStrip();
        return;
    }

    CustomGradient* gradient = _currentGradientId.isEmpty()
        ? nullptr
        : CustomGradientLibrary::Instance().FindByIdMutable(_currentGradientId);

    _strip->SetGradient(gradient);
    _builtinHint->setVisible(gradient == nullptr);
    _renameButton->setEnabled(gradient != nullptr);
    _deleteButton->setEnabled(gradient != nullptr);
    UpdateEditControlsEnabled();
}

void GradientBoxWidget::UpdatePreviewOnlyStrip() {
    _previewOnlyStrip->setStyleSheet(PreviewGradientCss(_combo->currentText()));
}

void GradientBoxWidget::OnAddClicked() {
    auto& newGradient = CustomGradientLibrary::Instance().Add();
    PopulateCombo(newGradient.id);
    OnComboSelectionChanged();
    emit LibraryStructureChanged();
}

void GradientBoxWidget::OnRenameClicked() {
    if (_currentGradientId.isEmpty()) return;
    auto* gradient = CustomGradientLibrary::Instance().FindByIdMutable(_currentGradientId);
    if (!gradient) return;

    bool ok = false;
    QString newName = QInputDialog::getText(this, "Rename Gradient", "Name:", QLineEdit::Normal, gradient->name, &ok);
    if (!ok || newName.trimmed().isEmpty()) return;

    gradient->name = newName.trimmed();
    CustomGradientLibrary::Instance().Save();
    PopulateCombo(_currentGradientId);
    emit LibraryStructureChanged();
}

void GradientBoxWidget::OnDeleteClicked() {
    if (_currentGradientId.isEmpty()) return;
    CustomGradientLibrary::Instance().Remove(_currentGradientId);
    _currentGradientId.clear();
    PopulateCombo();
    OnComboSelectionChanged();
    emit LibraryStructureChanged();
}

void GradientBoxWidget::OnStripSelectionChanged() {
    UpdateEditControlsEnabled();
}

void GradientBoxWidget::OnStripGradientChanged() {
    CustomGradientLibrary::Instance().Save();
    emit GradientEdited();
}

void GradientBoxWidget::UpdateEditControlsEnabled() {
    int idx = _strip->SelectedStopIndex();
    CustomGradient* gradient = _currentGradientId.isEmpty()
        ? nullptr
        : CustomGradientLibrary::Instance().FindByIdMutable(_currentGradientId);

    bool hasSelection = gradient && idx >= 0 && idx < static_cast<int>(gradient->stops.size());
    _swatchButton->setEnabled(hasSelection);
    _clearButton->setEnabled(gradient != nullptr);

    if (hasSelection) {
        const auto& stop = gradient->stops[idx];
        QColor color(stop.r, stop.g, stop.b);
        _swatchButton->setStyleSheet(QString("background-color: %1; border: 1px solid #555555;").arg(color.name()));
        _deleteStopButton->setEnabled(stop.offset != 0.0 && stop.offset != 1.0);
    } else {
        _swatchButton->setStyleSheet("background-color: #141418; border: 1px solid #555555;");
        _deleteStopButton->setEnabled(false);
    }
}

void GradientBoxWidget::OnSwatchClicked() {
    if (_currentGradientId.isEmpty()) return;
    auto* gradient = CustomGradientLibrary::Instance().FindByIdMutable(_currentGradientId);
    int idx = _strip->SelectedStopIndex();
    if (!gradient || idx < 0 || idx >= static_cast<int>(gradient->stops.size())) return;

    const auto& stop = gradient->stops[idx];
    QColor initial(stop.r, stop.g, stop.b);
    QColor chosen = QColorDialog::getColor(initial, this, "Stop Color");
    if (!chosen.isValid()) return;

    _strip->SetSelectedStopColor(chosen);
    UpdateEditControlsEnabled();
}

void GradientBoxWidget::OnDeleteStopClicked() {
    _strip->DeleteSelectedStop();
    UpdateEditControlsEnabled();
}

void GradientBoxWidget::OnClearClicked() {
    if (_currentGradientId.isEmpty()) return;
    auto* gradient = CustomGradientLibrary::Instance().FindByIdMutable(_currentGradientId);
    if (!gradient) return;

    gradient->stops = {
        GradientStop{0.0, 0xE0, 0x52, 0x4B},
        GradientStop{1.0, 0x24, 0x3A, 0x6B},
    };
    CustomGradientLibrary::Instance().Save();
    _strip->SetGradient(gradient); // resets selection, repaints
    UpdateEditControlsEnabled();
    emit GradientEdited();
}

} // namespace hl2::gui
