#pragma once

#include <functional>

#include <QString>
#include <QStringList>
#include <vector>
#include <QWizard>

// First-run setup wizard (2026-10-13, user: the next big thing is wide compatibility with other computers; a first-run wizard was on the list since
// 2026-09). A short guided pass for a new installation on any PC: what graphics this computer has and the drawing style that suits it, whether the
// radio is found (and on which network adapter), where the audio devices are chosen, and the Getting started checklist.
//
// The wizard does not talk to the main window directly: everything it needs comes through these small callbacks, supplied by
// MainWindow::ShowFirstRunWizard, so it can be built and looked at on its own.
namespace hl2::gui {

/// One entry of a pick list (an audio device, a band plan region). `id` is what gets saved.
struct FirstRunChoice {
    QString label;
    QString id;
    bool current = false;
};

struct FirstRunHooks {
    std::function<bool()> radioConnected;
    std::function<QString()> radioAdapterName;      // the network adapter the radio was found on, "" when unknown
    std::function<void()> connectRadio;             // the same as pressing the Connect button
    std::function<void()> openSettings;
    std::function<void(bool lowPower, bool gpuSpectrum)> applyGraphics;   // Low power mode on/off, GPU spectrum on/off
    std::function<QString()> checklistHtml;         // the "Getting started" checklist
    std::function<std::vector<FirstRunChoice>()> outputDevices;   // speakers / headphones
    std::function<std::vector<FirstRunChoice>()> inputDevices;    // microphone
    std::function<std::vector<FirstRunChoice>()> bandPlans;       // IARU regions
    std::function<QStringList()> operatorNow;                      // {callsign, grid square} as saved now
    std::function<void()> importSettings;                          // File > Import Settings
    std::function<void(const QString& call, const QString& grid, const QString& bandPlanId)> applyOperator;
    std::function<void(const QString& outputId, const QString& inputId)> applyAudio;
};

class FirstRunWizard : public QWizard {
    Q_OBJECT

public:
    FirstRunWizard(FirstRunHooks hooks, QWidget* parent = nullptr);

    /// What the graphics page ended up as: 0 = leave as it is, 1 = lightest (Low power mode), 2 = full quality (GPU spectrum).
    [[nodiscard]] int GraphicsChoice() const { return _graphicsChoice; }
    void SetGraphicsChoice(int choice) { _graphicsChoice = choice; }

    // Answers from the Operator and Audio pages, applied when the wizard is finished (not when it is skipped).
    QString call, grid, bandPlanId, outputId, inputId;
    bool operatorTouched = false;
    bool audioTouched = false;

    void done(int result) override;

private:
    FirstRunHooks _hooks;
    int _graphicsChoice = 0;
};

} // namespace hl2::gui
