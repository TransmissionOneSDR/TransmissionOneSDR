#pragma once

#include <vector>

#include <QMainWindow>
#include <QPointF>

#include "hl2/antenna/wire_antenna.hpp"

class QCloseEvent;
class QHideEvent;
class QShowEvent;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QTextEdit;
class QWidget;

// Antenna Designer (2026-10-20, user request: a wire antenna designer that works alongside the Antenna Analyzer). Pick the antenna type
// and the frequency; it gives the wire lengths, the estimated feed resistance, the matching transformer, the predicted SWR curve and the
// 2:1 bandwidth (hl2::antenna maths: planning estimates). "Use analyzer sweep" lays the Antenna Analyzer's measured sweep over the
// predicted curve and says how much wire to trim or add. Pure calculation and display: it never touches the radio.
namespace hl2::gui {

class MainWindow;

class AntennaDesignerWindow : public QMainWindow {
public:
    explicit AntennaDesignerWindow(MainWindow* mainWindow, QWidget* parent = nullptr);

    AntennaDesignerWindow(const AntennaDesignerWindow&) = delete;
    AntennaDesignerWindow& operator=(const AntennaDesignerWindow&) = delete;

    // For the Antenna Analyzer (2026-10-27): the frequency being designed for and the predicted SWR curve for the current inputs.
    [[nodiscard]] double DesignFrequencyMhz() const;
    /// Trim advice for the antenna type set here, aiming at `targetMhz` (the Antenna Analyzer shows it).
    [[nodiscard]] QString TrimAdviceFor(double targetMhz, double measuredMhz) const;
    [[nodiscard]] std::vector<QPointF> PredictedCurve(double startMhz, double stopMhz, int points) const;

protected:
    void closeEvent(QCloseEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    void Recompute();
    void UseAnalyzerSweep();
    [[nodiscard]] hl2::antenna::DesignInput ReadInput() const;
    void SaveInputs() const;

    MainWindow* _mainWindow;   // not owned
    QComboBox* _typeCombo = nullptr;
    QDoubleSpinBox* _freqSpin = nullptr;
    QComboBox* _bandCombo = nullptr;
    QDoubleSpinBox* _heightSpin = nullptr;
    QDoubleSpinBox* _diameterSpin = nullptr;
    QDoubleSpinBox* _velocitySpin = nullptr;
    QDoubleSpinBox* _apexSpin = nullptr;
    QComboBox* _groundCombo = nullptr;
    QDoubleSpinBox* _systemSpin = nullptr;
    QDoubleSpinBox* _ratioSpin = nullptr;
    QComboBox* _balunCombo = nullptr;
    QTextEdit* _results = nullptr;
    QLabel* _trimLabel = nullptr;
    QWidget* _illustration = nullptr;   // AntennaIllustration (defined in the .cpp)
    QWidget* _chart = nullptr;      // SwrCompareChart (defined in the .cpp)
    std::vector<hl2::antenna::SwrPoint> _measured;
    bool _loading = false;
};

} // namespace hl2::gui
