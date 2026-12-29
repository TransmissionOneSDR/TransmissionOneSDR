#include "dab_eq_panel.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>

#include "dab_view.hpp"
#include "eq_curve_widget.hpp"
#include "eq_style_widget.hpp"
#include "window_options_menu.hpp"

namespace hl2::gui {

namespace {
int SavedStyle() {
    const QSettings settings;
    return std::clamp(settings.value("dab/eqStyle", settings.value("rxeq/displayStyle", 0)).toInt(), 0, EqStyleWidget::kStyleCount);
}
}  // namespace

std::array<int, DabEq::kBands> DabEqSavedGains() {
    const QStringList saved = QSettings().value("dab/eq").toStringList();
    std::array<int, DabEq::kBands> gains{};
    for (int i = 0; i < DabEq::kBands; ++i) gains[static_cast<std::size_t>(i)] = std::clamp(saved.value(i).toInt(), -DabEq::kMostDb, DabEq::kMostDb);
    return gains;
}

void DabEqPanel::NextStyle() { QSettings().setValue("dab/eqStyle", (SavedStyle() + 1) % (EqStyleWidget::kStyleCount + 1)); }

DabEqPanel::DabEqPanel(bool hud, QWidget* parent) : QWidget(parent) {
    auto* eqLayout = new QVBoxLayout(this);
    eqLayout->setContentsMargins(0, 0, 0, 0);
    const auto gains = DabEqSavedGains();
    std::vector<QDoubleSpinBox*> spins;
    for (int i = 0; i < DabEq::kBands; ++i) {
        auto* spin = new QDoubleSpinBox(this);
        spin->setDecimals(0);
        spin->setRange(-DabEq::kMostDb, DabEq::kMostDb);
        spin->setValue(gains[static_cast<std::size_t>(i)]);
        spin->hide();   // the drawn views work it
        spins.push_back(spin);
    }
    for (QDoubleSpinBox* spin : spins) {
        connect(spin, &QDoubleSpinBox::valueChanged, this, [spins] {
            std::array<int, DabEq::kBands> now{};
            QStringList text;
            for (int i = 0; i < DabEq::kBands; ++i) {
                now[static_cast<std::size_t>(i)] = static_cast<int>(std::lround(spins[static_cast<std::size_t>(i)]->value()));
                text << QString::number(now[static_cast<std::size_t>(i)]);
            }
            QSettings().setValue("dab/eq", text);
            if (DabBoardLink().eqChanged) DabBoardLink().eqChanged(now);
        });
    }

    // The same choices as the other equalisers have: Display style, Gradient fills and Animate, saved for DAB alone.
    auto* row = new QWidget(this);
    auto* options = new QHBoxLayout(row);
    options->setContentsMargins(0, 0, 0, 0);
    options->addWidget(new QLabel("Display style:", row));
    auto* styleCombo = new QComboBox(row);
    styleCombo->addItem("Classic (graph and sliders)", 0);
    for (int i = 0; i < EqStyleWidget::kStyleCount; ++i)
        styleCombo->addItem(QString("%1. %2").arg(QChar('A' + i)).arg(EqStyleWidget::StyleName(static_cast<EqStyleWidget::Style>(i))), i + 1);
    styleCombo->setCurrentIndex(std::max(0, styleCombo->findData(SavedStyle())));
    styleCombo->setToolTip("How DAB's equaliser is drawn: the classic graph and sliders, or one of nine modern looks.");
    options->addWidget(styleCombo);
    auto* gradient = new QCheckBox("Gradient fills", row);
    gradient->setChecked(QSettings().value("dab/eqGradient", false).toBool());
    gradient->setToolTip("Fades the filled shapes of the modern looks instead of using a flat colour.");
    options->addWidget(gradient);
    auto* animate = new QCheckBox("Animate", row);
    animate->setChecked(QSettings().value("dab/eqAnimate", true).toBool());
    animate->setToolTip("The modern looks move with how loud the sound is in each band.");
    options->addWidget(animate);
    options->addStretch(1);
    auto* flat = new QPushButton("Flat", row);
    flat->setToolTip("Sets every band back to 0 dB.");
    options->addWidget(flat);
    eqLayout->addWidget(row);
    row->setVisible(!hud);
    connect(flat, &QPushButton::clicked, this, [spins] { for (QDoubleSpinBox* spin : spins) spin->setValue(0); });

    // Classic: the graph, with a slider for each band under it (the graph alone on a HUD).
    auto* classic = new QWidget(this);
    auto* classicLayout = new QVBoxLayout(classic);
    classicLayout->setContentsMargins(0, 0, 0, 0);
    auto* graph = new EqCurveWidget(classic);
    graph->SetFrequencies(std::vector<double>(DabEq::kHz.begin(), DabEq::kHz.end()));
    graph->SetGainRange(-DabEq::kMostDb, DabEq::kMostDb);
    graph->SetGainSpins(spins);
    graph->setFixedHeight(hud ? kHudHeight : 160);
    graph->setToolTip("Drag a numbered point up or down to set that band.");
    classicLayout->addWidget(graph);
    auto* bandRow = new QWidget(classic);
    auto* bands = new QHBoxLayout(bandRow);
    bands->setContentsMargins(0, 0, 0, 0);
    for (int i = 0; i < DabEq::kBands; ++i) {
        const double hz = DabEq::kHz[static_cast<std::size_t>(i)];
        const QString name = hz < 1000 ? QString::number(hz) : QString::number(hz / 1000) + "k";
        QDoubleSpinBox* spin = spins[static_cast<std::size_t>(i)];
        auto* column = new QVBoxLayout();
        auto* slider = new QSlider(Qt::Vertical, bandRow);
        slider->setRange(-DabEq::kMostDb, DabEq::kMostDb);
        slider->setValue(static_cast<int>(spin->value()));
        slider->setFixedHeight(90);
        slider->setToolTip(name + "Hz: up to louder, down to quieter (12 dB each way).");
        connect(slider, &QSlider::valueChanged, spin, [spin](int v) { spin->setValue(v); });
        connect(spin, &QDoubleSpinBox::valueChanged, slider, [slider](double v) { slider->setValue(static_cast<int>(std::lround(v))); });
        column->addWidget(slider, 0, Qt::AlignHCenter);
        column->addWidget(new QLabel(name, bandRow), 0, Qt::AlignHCenter);
        bands->addLayout(column);
    }
    classicLayout->addWidget(bandRow);
    bandRow->setVisible(!hud);
    eqLayout->addWidget(classic);

    auto* view = new EqStyleWidget(this);
    view->SetFrequencies(std::vector<double>(DabEq::kHz.begin(), DabEq::kHz.end()));
    view->SetSpins(spins);
    view->setFixedHeight(hud ? kHudHeight : 230);
    if (hud) {
        view->SetViewScale(0.75);
        view->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    }
    view->setToolTip("Drag a band up or down, or turn the mouse wheel over it; double-click puts it back to 0 dB. It changes DAB's sound only.");
    view->SetLevelSource(
        [] { return DabBoardLink().bandLevels ? DabBoardLink().bandLevels() : std::vector<double>(DabEq::kBands, -100.0); },
        [](bool) {});
    eqLayout->addWidget(view);

    const auto apply = [styleCombo, gradient, animate, view, classic] {
        const int choice = styleCombo->currentData().toInt();
        classic->setVisible(choice == 0);
        view->setVisible(choice != 0);
        if (choice != 0 && view->CurrentStyle() != static_cast<EqStyleWidget::Style>(choice - 1)) view->SetStyle(static_cast<EqStyleWidget::Style>(choice - 1));
        view->SetGradientFills(gradient->isChecked());
        view->SetAnimate(animate->isChecked());
    };
    connect(styleCombo, &QComboBox::currentIndexChanged, this, [styleCombo, apply] {
        QSettings().setValue("dab/eqStyle", styleCombo->currentData().toInt());
        apply();
    });
    connect(gradient, &QCheckBox::toggled, this, [apply](bool on) {
        QSettings().setValue("dab/eqGradient", on);
        apply();
    });
    connect(animate, &QCheckBox::toggled, this, [apply](bool on) {
        QSettings().setValue("dab/eqAnimate", on);
        apply();
    });
    apply();
    _sync = [spins, styleCombo, gradient, animate, apply] {
        const auto saved = DabEqSavedGains();
        for (int i = 0; i < DabEq::kBands; ++i) {
            QDoubleSpinBox* spin = spins[static_cast<std::size_t>(i)];
            if (static_cast<int>(std::lround(spin->value())) != saved[static_cast<std::size_t>(i)]) spin->setValue(saved[static_cast<std::size_t>(i)]);
        }
        const int style = std::max(0, styleCombo->findData(SavedStyle()));
        const bool wantGradient = QSettings().value("dab/eqGradient", false).toBool();
        const bool wantAnimate = QSettings().value("dab/eqAnimate", true).toBool();
        if (style == styleCombo->currentIndex() && wantGradient == gradient->isChecked() && wantAnimate == animate->isChecked()) return;
        const QSignalBlocker a(styleCombo), b(gradient), c(animate);
        styleCombo->setCurrentIndex(style);
        gradient->setChecked(wantGradient);
        animate->setChecked(wantAnimate);
        apply();
    };
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this] { Sync(); });
    timer->start(500);
    // Right-click on the window's equaliser: the graphics to choose from, listed in the menu, as on the RX equaliser.
    if (!hud) {
        EnableWindowOptionsMenu(this, {false, {},
            {{"Gradient fills", [p = QPointer<QWidget>(gradient)]() -> QWidget* { return p; }},
             {"Animate", [p = QPointer<QWidget>(animate)]() -> QWidget* { return p; }}},
            false,
            {{"DAB EQ graphic", [p = QPointer<QWidget>(styleCombo)]() -> QWidget* { return p; }}}});
    }
}

void DabEqPanel::Sync() {
    if (_sync) _sync();
}

} // namespace hl2::gui
