#include "first_run_wizard.hpp"

#include <utility>

#include <QButtonGroup>
#include <QComboBox>
#include <QFormLayout>
#include <QLineEdit>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>
#include <QWizardPage>

#include "gpu_detection.hpp"
#include "hl2/protocol/metis_discovery.hpp"
#include "theme.hpp"

namespace hl2::gui {

namespace {

QLabel* MakeText(const QString& html, QWidget* parent) {
    auto* label = new QLabel(html, parent);
    label->setTextFormat(Qt::RichText);
    label->setWordWrap(true);
    label->setOpenExternalLinks(false);
    return label;
}

class WelcomePage : public QWizardPage {
public:
    WelcomePage(const FirstRunHooks& hooks, QWidget* parent) : QWizardPage(parent) {
        setTitle("Welcome to Transmission One SDR");
        auto* layout = new QVBoxLayout(this);
        layout->addWidget(MakeText(
            "<p>This short set-up gets the program ready for <b>this computer</b>. It takes about a minute and you can change everything "
            "later in <i>View &gt; Settings</i>.</p>"
            "<ol>"
            "<li><b>Graphics</b> - the program looks at this PC's graphics and suggests the drawing style that works best on it.</li>"
            "<li><b>Radio</b> - checks that your Hermes Lite 2 is found, and on which network connection.</li>"
            "<li><b>You</b> - your callsign, grid square and the band plan for your part of the world.</li>"
            "<li><b>Audio</b> - choose your speakers or headphones and your microphone.</li>"
            "<li><b>Finish</b> - a checklist of what else is worth setting up.</li>"
            "</ol>"
            "<p>You can run this again at any time from <i>Help &gt; Setup wizard</i>.</p>", this));
        if (hooks.importSettings) {
            layout->addWidget(MakeText("<p>Moving from another computer or reinstalling? Bring your settings across first:</p>", this));
            auto* import = new QPushButton("Import settings from a file...", this);
            layout->addWidget(import);
            connect(import, &QPushButton::clicked, this, [hooks] { hooks.importSettings(); });
        }
        layout->addStretch();
    }
};

// ---- Graphics ----------------------------------------------------------------------------------------------------------------------
class GraphicsPage : public QWizardPage {
public:
    explicit GraphicsPage(QWidget* parent) : QWizardPage(parent) {
        setTitle("Graphics");
        setSubTitle("The spectrum and waterfall can be drawn by the processor (works on every PC) or by the graphics card (smoother, more effects).");
        auto* layout = new QVBoxLayout(this);

        const GpuReport report = DetectGpus();
        const int backend = QSettings().value("gui/rendererBackend", 0).toInt();
        std::string reason;
        const bool gpuUsable = GpuRenderingUsable(backend, &reason);

        QString found;
        int recommended = 1;
        if (!report.hasRealAdapter) {
            found = "<p>No graphics driver was found on this PC (Windows is using its basic display driver). Installing the latest graphics driver from "
                    "your computer or graphics card maker is recommended.</p>";
        } else {
            const GpuAdapter& primary = report.adapters[static_cast<size_t>(report.primaryIndex)];
            found = QString("<p>This PC has: <b>%1</b> (%2, %3).</p>")
                        .arg(QString::fromStdString(primary.name), QString::fromStdString(primary.vendor),
                             primary.isIntegrated ? "onboard graphics that share the computer's memory"
                                                  : QString("a dedicated graphics card, %1 MB of its own memory").arg(primary.dedicatedVideoMemoryBytes / (1024ull * 1024ull)));
            int realCount = 0;
            for (const auto& a : report.adapters) if (!a.isSoftware) ++realCount;
            if (realCount > 1) found += "<p>It has more than one graphics adapter (common on laptops); the program uses whichever Windows gives it.</p>";
            if (!primary.isIntegrated && gpuUsable) recommended = 2;
        }
        if (!gpuUsable) found += QString("<p>GPU drawing is <b>not available</b> here: %1.</p>").arg(QString::fromStdString(reason));
        layout->addWidget(MakeText(found, this));

        _group = new QButtonGroup(this);
        struct Choice { int id; QString text; bool enabled; };
        const Choice choices[] = {
            {1, "Lightest - drawn by the processor, 3D off (Low power mode).\nWorks on every PC.", true},
            {2, "Full quality - drawn by the graphics card (GPU spectrum).\n3D views can be turned on later in Settings.", gpuUsable},
            {0, "Leave the display settings as they are.", true},
        };
        for (const Choice& c : choices) {
            auto* radio = new QRadioButton(c.text + (c.id == recommended ? "  (recommended)" : QString()), this);
            radio->setEnabled(c.enabled);
            if (c.id == recommended) radio->setChecked(true);
            _group->addButton(radio, c.id);
            layout->addWidget(radio);
        }
        layout->addStretch();
    }

    bool validatePage() override {
        static_cast<FirstRunWizard*>(wizard())->SetGraphicsChoice(_group->checkedId());
        return true;
    }

private:
    QButtonGroup* _group = nullptr;
};

// ---- Radio -------------------------------------------------------------------------------------------------------------------------
class RadioPage : public QWizardPage {
public:
    RadioPage(const FirstRunHooks& hooks, QWidget* parent) : QWizardPage(parent), _hooks(hooks) {
        setTitle("Radio");
        setSubTitle("Switch the Hermes Lite 2 on and connect it to this PC's network, then press Connect.");
        auto* layout = new QVBoxLayout(this);
        _status = MakeText({}, this);
        layout->addWidget(_status);
        _connect = new QPushButton("Connect", this);
        layout->addWidget(_connect);
        QString list;
        for (const auto& a : hl2::protocol::MetisDiscovery::ListAdapters()) list += "<li>" + QString::fromStdString(a.Name()) + "</li>";
        if (!list.isEmpty()) layout->addWidget(MakeText("<p>Network connections on this PC:</p><ul>" + list + "</ul>", this));
        layout->addWidget(MakeText(
            "<p>If the radio is not found and this PC has several network connections (Ethernet, Wi-Fi, VPN), choose the one the radio is plugged into in "
            "<i>Settings &gt; Radio Options &gt; Network adapter</i>.</p>", this));
        auto* settings = new QPushButton("Open Settings", this);
        layout->addWidget(settings);
        layout->addStretch();
        connect(_connect, &QPushButton::clicked, this, [this] {
            if (_hooks.connectRadio) _hooks.connectRadio();
        });
        connect(settings, &QPushButton::clicked, this, [this] { if (_hooks.openSettings) _hooks.openSettings(); });
        _timer = new QTimer(this);
        connect(_timer, &QTimer::timeout, this, [this] { Refresh(); });
        _timer->start(1000);
        Refresh();
    }

private:
    void Refresh() {
        const bool connected = _hooks.radioConnected && _hooks.radioConnected();
        const QString adapter = _hooks.radioAdapterName ? _hooks.radioAdapterName() : QString();
        if (connected) {
            _status->setText("<p><b style='color:#3fb950'>&#10003;</b> &nbsp;The radio is connected" +
                             (adapter.isEmpty() ? QString() : QString(", found on <b>%1</b>").arg(adapter.toHtmlEscaped())) + ".</p>");
        } else {
            _status->setText("<p><b style='color:#d9483b'>&#10007;</b> &nbsp;The radio is not connected yet. You can skip this and connect later with the "
                             "Connect button on the main window.</p>");
        }
        _connect->setEnabled(!connected);
    }

    FirstRunHooks _hooks;
    QLabel* _status = nullptr;
    QPushButton* _connect = nullptr;
    QTimer* _timer = nullptr;
};

// ---- Audio -------------------------------------------------------------------------------------------------------------------------
class OperatorPage : public QWizardPage {
public:
    OperatorPage(const FirstRunHooks& hooks, QWidget* parent) : QWizardPage(parent) {
        setTitle("You");
        setSubTitle("Used for FT8/FT4 and WSPR, the logbook, and the band plan drawn on the spectrum. All optional.");
        auto* form = new QFormLayout(this);
        const QStringList now = hooks.operatorNow ? hooks.operatorNow() : QStringList{QString(), QString()};
        _call = new QLineEdit(now.value(0), this);
        _call->setPlaceholderText("e.g. M0ABC");
        _grid = new QLineEdit(now.value(1), this);
        _grid->setPlaceholderText("e.g. IO91");
        _grid->setMaxLength(8);
        _plan = new QComboBox(this);
        if (hooks.bandPlans) {
            for (const FirstRunChoice& c : hooks.bandPlans()) {
                _plan->addItem(c.label, c.id);
                if (c.current) _plan->setCurrentIndex(_plan->count() - 1);
            }
        }
        form->addRow("Callsign:", _call);
        form->addRow("Grid square:", _grid);
        form->addRow("Band plan:", _plan);
    }

    bool validatePage() override {
        auto* w = static_cast<FirstRunWizard*>(wizard());
        w->call = _call->text().trimmed().toUpper();
        w->grid = _grid->text().trimmed();
        w->bandPlanId = _plan->currentData().toString();
        w->operatorTouched = true;
        return true;
    }

private:
    QLineEdit* _call = nullptr;
    QLineEdit* _grid = nullptr;
    QComboBox* _plan = nullptr;
};

class AudioPage : public QWizardPage {
public:
    AudioPage(const FirstRunHooks& hooks, QWidget* parent) : QWizardPage(parent), _hooks(hooks) {
        setTitle("Audio");
        setSubTitle("Where the sound of the radio goes, and where your voice comes from.");
        auto* layout = new QVBoxLayout(this);
        auto* form = new QFormLayout();
        auto fill = [this](QComboBox* box, const std::function<std::vector<FirstRunChoice>()>& list) {
            if (!list) return;
            for (const FirstRunChoice& c : list()) {
                box->addItem(c.label, c.id);
                if (c.current) box->setCurrentIndex(box->count() - 1);
            }
        };
        _output = new QComboBox(this);
        fill(_output, hooks.outputDevices);
        _input = new QComboBox(this);
        fill(_input, hooks.inputDevices);
        form->addRow("Speakers / headphones:", _output);
        form->addRow("Microphone:", _input);
        layout->addLayout(form);
        layout->addWidget(MakeText(
            "<p>The Windows default devices are used until you choose others. If you have a professional audio interface (for example a MOTU or "
            "Focusrite), pick its <b>ASIO</b> driver in <i>Settings &gt; Audio</i> and set the <b>buffer size</b> there (64 samples gives the lowest "
            "delay; raise it if you hear crackles). Changes apply the next time you connect.</p>"
            "<p>Once you are transmitting, the <i>TX Setup Wizard</i> (<i>Settings &gt; Transmit</i>) tunes your microphone, and the <i>RX EQ "
            "Wizard</i> (<i>Settings &gt; Receive &gt; RX1 / RX2 Graphic EQ</i>) tunes your listening.</p>", this));
        auto* open = new QPushButton("Open Settings", this);
        layout->addWidget(open);
        layout->addStretch();
        connect(open, &QPushButton::clicked, this, [this] { if (_hooks.openSettings) _hooks.openSettings(); });
    }

    bool validatePage() override {
        auto* w = static_cast<FirstRunWizard*>(wizard());
        w->outputId = _output->currentData().toString();
        w->inputId = _input->currentData().toString();
        w->audioTouched = _output->count() > 0 && _input->count() > 0;
        return true;
    }

private:
    FirstRunHooks _hooks;
    QComboBox* _output = nullptr;
    QComboBox* _input = nullptr;
};

// ---- Finish ------------------------------------------------------------------------------------------------------------------------
class FinishPage : public QWizardPage {
public:
    FinishPage(const FirstRunHooks& hooks, QWidget* parent) : QWizardPage(parent), _hooks(hooks) {
        setTitle("All set");
        setFinalPage(true);
        auto* layout = new QVBoxLayout(this);
        _checklist = MakeText({}, this);
        layout->addWidget(_checklist);
        layout->addWidget(MakeText("<p>Run this set-up again any time from <i>Help &gt; Setup wizard</i>.</p>", this));
        layout->addStretch();
    }

    void initializePage() override {
        // Built when the page opens, so it shows the state after the radio step.
        _checklist->setText(_hooks.checklistHtml ? _hooks.checklistHtml() : QString());
    }

private:
    FirstRunHooks _hooks;
    QLabel* _checklist = nullptr;
};

} // namespace

FirstRunWizard::FirstRunWizard(FirstRunHooks hooks, QWidget* parent) : QWizard(parent), _hooks(std::move(hooks)) {
    setWindowTitle("Transmission One SDR - set-up");
    MarkAsPanel(this);   // floating panels follow RX1's accent colour and the panel gradient (see theme.hpp)
    setStyleSheet(PanelStyleSheet());
    setWizardStyle(QWizard::ClassicStyle);
    setOption(QWizard::NoBackButtonOnStartPage, true);
    setOption(QWizard::HaveHelpButton, false);
    setButtonText(QWizard::CancelButton, "Skip set-up");
    setMinimumSize(640, 480);

    addPage(new WelcomePage(_hooks, this));
    addPage(new GraphicsPage(this));
    addPage(new RadioPage(_hooks, this));
    addPage(new OperatorPage(_hooks, this));
    addPage(new AudioPage(_hooks, this));
    addPage(new FinishPage(_hooks, this));
}

void FirstRunWizard::done(int result) {
    // Finishing applies the graphics choice; skipping applies nothing. Either way the wizard does not come back by itself (it stays under
    // Help > Setup wizard).
    if (result == QDialog::Accepted && _hooks.applyGraphics) {
        if (_graphicsChoice == 1) _hooks.applyGraphics(true, false);
        else if (_graphicsChoice == 2) _hooks.applyGraphics(false, true);
    }
    if (result == QDialog::Accepted) {
        if (operatorTouched && _hooks.applyOperator) _hooks.applyOperator(call, grid, bandPlanId);
        if (audioTouched && _hooks.applyAudio) _hooks.applyAudio(outputId, inputId);
    }
    QSettings().setValue("firstRun/completed", true);
    QWizard::done(result);
}

} // namespace hl2::gui
