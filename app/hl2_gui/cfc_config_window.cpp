#include "cfc_config_window.hpp"
#include "window_options_menu.hpp"

#include <QCloseEvent>
#include <QComboBox>
#include <QSettings>
#include <QDoubleSpinBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>
#include <QWidget>

#include "auto_height_window.hpp"
#include "eq_band_meter.hpp"
#include "eq_curve_widget.hpp"
#include "eq_style_widget.hpp"
#include "main_window.hpp"
#include "theme.hpp"

namespace hl2::gui {

CfcConfigWindow::CfcConfigWindow(MainWindow* mainWindow, QWidget* parent)
    : QMainWindow(parent), _mainWindow(mainWindow) {
    EnableWindowOptionsMenu(this, {false, {}, {}, true});   // right-click: Settings and close (its controls are only worked in the window)
    BuildUi();

    // Scrolls, and keeps the height the operator gives it - see ScrollFit (auto_height_window.hpp).
    QSettings settings;
    if (settings.contains("cfcConfigWindow/pos")) move(settings.value("cfcConfigWindow/pos").toPoint());
    resize(settings.value("cfcConfigWindow/width", 820).toInt(), height());
    QWidget* content = takeCentralWidget();   // or setting the scroll area as central widget would delete it
    new ScrollFit(this, content, "cfcConfigWindow");
}

void CfcConfigWindow::closeEvent(QCloseEvent* event) {
    SaveAutoHeightGeometry(this, "cfcConfigWindow");
    // "shown" persisted in MainWindow's own destructor, not here - see its
    // own remarks (this closeEvent also fires on whole-app quit, not just
    // a user closing this one window).
    event->ignore();
    hide();
}

void CfcConfigWindow::BuildUi() {
    setWindowTitle("Transmission One SDR TX CFC - Configure Curve");
    MarkAsPanel(this);   // floating panels follow RX1's accent colour (see theme.hpp)
    setStyleSheet(PanelStyleSheet());
    resize(820, 900);

    // Rebuilt like the other equalisers (2026-10-08, user: "the configure curve panel can we have that made the same way as the other
    // equalisers"): a curve graph with draggable band dots and a fader strip per band, one for the compression and one for the post-EQ,
    // plus a row for the band frequencies and weights. The spin boxes stay the real, persisted controls (built by SettingsWindow and read by
    // MainWindow::OnCfcSettingsChanged); they are moved here from the hidden holder, so every existing connection keeps working.
    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);
    constexpr int n = MainWindow::CfcNodeCount;

    auto freqsNow = [mw = _mainWindow] {
        std::vector<double> f(n);
        for (int i = 0; i < n; ++i) f[static_cast<size_t>(i)] = mw->_cfcFreqSpins[static_cast<size_t>(i)]->value();
        return f;
    };

    // Display style (2026-12-14, the equalisers' LED columns here too): the curve graph and fader strips, or one LED column for each band.
    auto* styleRow = new QHBoxLayout();
    styleRow->addWidget(new QLabel("Display style:", central));
    auto* style = new QComboBox(central);
    style->addItem("Classic (graph and sliders)");
    style->addItem("LED columns");
    style->setCurrentIndex(std::clamp(QSettings().value("cfc/displayStyle", 0).toInt(), 0, 1));
    styleRow->addWidget(style);
    styleRow->addStretch(1);
    layout->addLayout(styleRow);
    connect(style, &QComboBox::currentIndexChanged, this, [](int index) { QSettings().setValue("cfc/displayStyle", index); });

    auto buildGroup = [&](const QString& title, std::array<QDoubleSpinBox*, n>& spins, double minDb, double maxDb, bool withFreq) {
        auto* group = new QGroupBox(title, central);
        auto* groupLayout = new QVBoxLayout(group);
        auto* graph = new EqCurveWidget(group);
        graph->SetFrequencies(freqsNow());
        graph->SetGainRange(minDb, maxDb);
        std::vector<QDoubleSpinBox*> v(spins.begin(), spins.end());
        graph->SetGainSpins(v);
        groupLayout->addWidget(graph);
        auto* columns = new EqStyleWidget(group);
        columns->SetStyle(EqStyleWidget::Style::LedColumns);
        columns->SetFrequencies(freqsNow());
        columns->SetSpins(v);
        columns->SetFullScale(true);   // every value can be clicked: compression runs to 40 dB
        groupLayout->addWidget(columns, 1);
        for (auto* freqSpin : _mainWindow->_cfcFreqSpins) {
            connect(freqSpin, &QDoubleSpinBox::valueChanged, columns, [columns, freqsNow] { columns->SetFrequencies(freqsNow()); });
        }
        const auto show = [graph, columns](int index) {
            graph->setVisible(index == 0);
            columns->setVisible(index != 0);
        };
        show(style->currentIndex());
        connect(style, &QComboBox::currentIndexChanged, group, show);
        for (auto* freqSpin : _mainWindow->_cfcFreqSpins) {
            connect(freqSpin, &QDoubleSpinBox::valueChanged, graph, [graph, freqsNow] { graph->SetFrequencies(freqsNow()); });
        }
        auto* row = new QWidget(group);
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        for (int i = 0; i < n; ++i) {
            auto* column = new QWidget(row);
            auto* columnLayout = new QVBoxLayout(column);
            columnLayout->setContentsMargins(2, 0, 2, 0);
            if (withFreq) {
                auto* freqSpin = _mainWindow->_cfcFreqSpins[static_cast<size_t>(i)];
                freqSpin->setParent(column);
                freqSpin->setDecimals(0);
                freqSpin->setSuffix(" Hz");
                columnLayout->addWidget(freqSpin);
            } else {
                auto* label = new QLabel(QString("%1").arg(static_cast<int>(_mainWindow->_cfcFreqSpins[static_cast<size_t>(i)]->value())), column);
                label->setAlignment(Qt::AlignCenter);
                columnLayout->addWidget(label);
            }
            auto* strip = new EqBandMeter(column);
            strip->SetSpin(spins[static_cast<size_t>(i)]);
            strip->SetGainRange(minDb, maxDb);
            strip->SetBandIndex(i);
            strip->SetFrequencyHz(_mainWindow->_cfcFreqSpins[static_cast<size_t>(i)]->value());
            strip->setMinimumHeight(110);
            columnLayout->addWidget(strip, 1);
            strip->setVisible(style->currentIndex() == 0);
            connect(style, &QComboBox::currentIndexChanged, strip, [strip](int index) { strip->setVisible(index == 0); });
            spins[static_cast<size_t>(i)]->setParent(column);
            spins[static_cast<size_t>(i)]->setDecimals(1);
            columnLayout->addWidget(spins[static_cast<size_t>(i)]);
            rowLayout->addWidget(column);
        }
        groupLayout->addWidget(row);
        layout->addWidget(group, 1);
    };

    buildGroup("Compression (dB per band)", _mainWindow->_cfcCompSpins, 0.0, 40.0, /*withFreq=*/true);
    buildGroup("Post-EQ (dB per band)", _mainWindow->_cfcPostEqSpins, -20.0, 20.0, /*withFreq=*/false);

    auto* weightGroup = new QGroupBox("Weight (how strongly each band pulls the curve)", central);
    auto* weightLayout = new QHBoxLayout(weightGroup);
    for (int i = 0; i < n; ++i) {
        auto* weightSpin = _mainWindow->_cfcWeightSpins[static_cast<size_t>(i)];
        weightSpin->setParent(weightGroup);
        weightSpin->setDecimals(1);
        weightLayout->addWidget(weightSpin);
    }
    layout->addWidget(weightGroup);
    setCentralWidget(central);
}

} // namespace hl2::gui
