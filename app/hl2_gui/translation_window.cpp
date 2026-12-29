#include "translation_window.hpp"
#include "window_options_menu.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QTextBlock>
#include <QTextDocument>
#include <QProgressBar>
#include <QScrollArea>
#include <QPushButton>
#include <QSettings>
#include <QSlider>
#include <QSpinBox>
#include <QThread>
#include <QVBoxLayout>

#include "hl2/logbook/callsign_finder.hpp"
#include "hl2/logbook/dxcc_lookup.hpp"
#include "hl2/logbook/geo_math.hpp"
#include "hl2/translate/model_catalog.hpp"
#include "hl2/translate/text_translator.hpp"
#include "hl2/translate/voice_catalog.hpp"
#include "theme.hpp"
#include "translation_service.hpp"
#include "window_placement.hpp"

namespace hl2::gui {

TranslationWindow::TranslationWindow(TranslationService* service, QWidget* parent)
    : QMainWindow(parent), _service(service) {
    EnableWindowOptionsMenu(this, {true, {}, {}, true});   // right-click: this window's tick boxes and drop-downs
    OfferHudInOptionsMenu(this, "captions");
    setWindowTitle("Transmission One SDR Live Translation");
    MarkAsPanel(this);   // floating panels follow RX1's accent colour and the panel gradient (see theme.hpp)
    setStyleSheet(PanelStyleSheet());
    resize(760, 940);
    BuildUi();

    QSettings settings;
    if (settings.contains("translationWindow/geometry")) restoreGeometry(settings.value("translationWindow/geometry").toByteArray());
    hl2::gui::KeepOnAScreen(this);

    connect(_service, &TranslationService::CaptionReady, this, &TranslationWindow::OnCaption);
    connect(_service, &TranslationService::StatusChanged, this, &TranslationWindow::OnStatus);
    connect(_service, &TranslationService::DownloadProgress, this, &TranslationWindow::OnDownloadProgress);
    connect(_service, &TranslationService::DownloadFinished, this, &TranslationWindow::OnDownloadFinished);
    connect(_service, &TranslationService::VoiceStatusChanged, this, &TranslationWindow::OnVoiceStatus);
    connect(_service, &TranslationService::VoiceDownloadProgress, this, &TranslationWindow::OnVoiceDownloadProgress);
    connect(_service, &TranslationService::VoiceDownloadFinished, this, &TranslationWindow::OnVoiceDownloadFinished);
    connect(_service, &TranslationService::TxStatusChanged, this, &TranslationWindow::OnTxStatus);
    connect(_service, &TranslationService::TxTranslated, this, &TranslationWindow::OnTxTranslated);
    connect(_service, &TranslationService::TxDictationChanged, this, &TranslationWindow::OnTxDictationChanged);
    connect(_service, &TranslationService::TxTransmitState, this, &TranslationWindow::OnTxTransmitState);
    connect(_service, &TranslationService::TxModelDownloadProgress, this, &TranslationWindow::OnTxModelDownloadProgress);
    connect(_service, &TranslationService::TxModelDownloadFinished, this, &TranslationWindow::OnTxModelDownloadFinished);
    connect(_service, &TranslationService::SpeakEnabledChanged, this, [this](bool enabled) {
        QSignalBlocker blocker(_speakCheck);
        _speakCheck->setChecked(enabled);
    });
    connect(_service, &TranslationService::EnabledChanged, this, [this](bool enabled) {
        QSignalBlocker blocker(_enableCheck);
        _enableCheck->setChecked(enabled);
    });
    SyncFromService();
    RefreshModelState();
    RefreshVoiceModelState();
    RefreshTxModelState();
}

void TranslationWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    SyncFromService(); // the service keeps running while this window is closed: never show what it looked like before
}

void TranslationWindow::SyncFromService() {
    auto setChecked = [](QCheckBox* box, bool on) {
        QSignalBlocker blocker(box);
        box->setChecked(on);
    };
    setChecked(_enableCheck, _service->Enabled());
    setChecked(_speakCheck, _service->SpeakEnabled());
    {
        QSignalBlocker blocker(_txModelCombo);
        const int index = _txModelCombo->findData(_service->TxModelId());
        if (index >= 0) _txModelCombo->setCurrentIndex(index);
    }
    OnStatus(_service->LastStatus().text, _service->LastStatus().failed);
    OnVoiceStatus(_service->LastVoiceStatus().text, _service->LastVoiceStatus().failed);
    OnTxStatus(_service->LastTxStatus().text, _service->LastTxStatus().failed);
    RefreshModelState();
    RefreshVoiceModelState();
    RefreshTxModelState();
}

void TranslationWindow::BuildUi() {
    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);

    auto* intro = new QLabel(
        "Shows what the other station is saying as text. The receive audio is recognised on this PC (nothing is "
        "sent over the internet), and can be translated to English at the same time. HF signals are noisy, so expect "
        "mistakes - especially in callsigns and numbers.",
        central);
    intro->setWordWrap(true);
    layout->addWidget(intro);

    _enableCheck = new QCheckBox("Show live captions for receiver 1", central);
    _enableCheck->setChecked(_service->Enabled());
    layout->addWidget(_enableCheck);

    // Speech model.
    auto* modelGroup = new QGroupBox("Speech model", central);
    auto* modelForm = new QFormLayout(modelGroup);
    _modelCombo = new QComboBox(modelGroup);
    for (const auto& model : hl2::translate::WhisperModels()) {
        _modelCombo->addItem(QString::fromUtf8(model.label), QString::fromLatin1(model.id));
    }
    const int current = _modelCombo->findData(_service->ModelId());
    _modelCombo->setCurrentIndex(current >= 0 ? current : 1);
    modelForm->addRow("Model:", _modelCombo);

    auto* downloadRow = new QWidget(modelGroup);
    auto* downloadLayout = new QHBoxLayout(downloadRow);
    downloadLayout->setContentsMargins(0, 0, 0, 0);
    _modelStatus = new QLabel(downloadRow);
    _downloadButton = new QPushButton("Download", downloadRow);
    downloadLayout->addWidget(_modelStatus, 1);
    downloadLayout->addWidget(_downloadButton);
    modelForm->addRow(downloadRow);
    _progress = new QProgressBar(modelGroup);
    _progress->setRange(0, 100);
    _progress->hide();
    modelForm->addRow(_progress);
    auto* modelHint = new QLabel(
        "Models are downloaded once from the whisper.cpp model collection on Hugging Face and kept on this PC. Larger "
        "models are more accurate but need a faster computer.",
        modelGroup);
    modelHint->setWordWrap(true);
    modelForm->addRow(modelHint);
    layout->addWidget(modelGroup);

    // Options.
    auto* optionsGroup = new QGroupBox("Options", central);
    auto* optionsForm = new QFormLayout(optionsGroup);
    _languageCombo = new QComboBox(optionsGroup);
    for (const auto& language : hl2::translate::SpokenLanguages()) {
        _languageCombo->addItem(QString::fromUtf8(language.name), QString::fromLatin1(language.code));
    }
    const int languageIndex = _languageCombo->findData(_service->Language());
    _languageCombo->setCurrentIndex(languageIndex >= 0 ? languageIndex : 0);
    optionsForm->addRow("Language spoken:", _languageCombo);

    _modeCombo = new QComboBox(optionsGroup);
    _modeCombo->addItem("Translate to English", true);
    _modeCombo->addItem("Show what was said, in the language spoken", false);
    _modeCombo->setCurrentIndex(_service->TranslateToEnglish() ? 0 : 1);
    optionsForm->addRow("Captions:", _modeCombo);

    auto* hamGlossaryCheck = new QCheckBox("Use amateur-radio vocabulary (keeps terms such as DX spots, cluster, repeater and \"over\")", optionsGroup);
    hamGlossaryCheck->setChecked(_service->HamGlossary());
    optionsForm->addRow(hamGlossaryCheck);
    connect(hamGlossaryCheck, &QCheckBox::toggled, _service, &TranslationService::SetHamGlossary);

    _threadsSpin = new QSpinBox(optionsGroup);
    _threadsSpin->setRange(0, 32);
    _threadsSpin->setSpecialValueText("Automatic");
    _threadsSpin->setValue(_service->Threads());
    optionsForm->addRow("Processor threads:", _threadsSpin);
    layout->addWidget(optionsGroup);

    // Spoken translation.
    auto* speakGroup = new QGroupBox("Spoken translation", central);
    auto* speakForm = new QFormLayout(speakGroup);
    _speakCheck = new QCheckBox("Speak the English translation (the radio is turned down while it speaks)", speakGroup);
    _speakCheck->setChecked(_service->SpeakEnabled());
    speakForm->addRow(_speakCheck);
    auto* doubtfulCheck = new QCheckBox("Also read doubtful lines aloud", speakGroup);
    doubtfulCheck->setToolTip("<qt>Lines the program is not sure it heard correctly (marked ? here, grey italics in the caption box) are "
                              "normally shown but not read aloud. Tick to hear them too: some of what is read may be wrong.</qt>");
    doubtfulCheck->setChecked(QSettings().value("translation/speakDoubtful", false).toBool());
    connect(doubtfulCheck, &QCheckBox::toggled, doubtfulCheck, [](bool on) { QSettings().setValue("translation/speakDoubtful", on); });
    speakForm->addRow(doubtfulCheck);

    _voiceModelCombo = new QComboBox(speakGroup);
    for (const auto& model : hl2::translate::TtsModels()) {
        _voiceModelCombo->addItem(QString::fromUtf8(model.label), QString::fromLatin1(model.id));
    }
    const int voiceModelIndex = _voiceModelCombo->findData(_service->VoiceModelId());
    _voiceModelCombo->setCurrentIndex(voiceModelIndex >= 0 ? voiceModelIndex : 0);
    speakForm->addRow("Voice model:", _voiceModelCombo);

    auto* voiceDownloadRow = new QWidget(speakGroup);
    auto* voiceDownloadLayout = new QHBoxLayout(voiceDownloadRow);
    voiceDownloadLayout->setContentsMargins(0, 0, 0, 0);
    _voiceModelStatus = new QLabel(voiceDownloadRow);
    _voiceDownloadButton = new QPushButton("Download", voiceDownloadRow);
    voiceDownloadLayout->addWidget(_voiceModelStatus, 1);
    voiceDownloadLayout->addWidget(_voiceDownloadButton);
    speakForm->addRow(voiceDownloadRow);
    _voiceProgress = new QProgressBar(speakGroup);
    _voiceProgress->setRange(0, 100);
    _voiceProgress->hide();
    speakForm->addRow(_voiceProgress);

    _voiceCombo = new QComboBox(speakGroup);
    for (const auto& voice : hl2::translate::EnglishVoices()) {
        _voiceCombo->addItem(QString::fromUtf8(voice.label), voice.speakerId);
    }
    const int voiceIndex = _voiceCombo->findData(_service->VoiceId());
    _voiceCombo->setCurrentIndex(voiceIndex >= 0 ? voiceIndex : 0);
    speakForm->addRow("Voice:", _voiceCombo);

    auto makeSlider = [speakGroup](int minimum, int maximum, int value, QLabel** label) {
        auto* row = new QWidget(speakGroup);
        auto* rowLayout = new QHBoxLayout(row);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        auto* slider = new QSlider(Qt::Horizontal, row);
        slider->setRange(minimum, maximum);
        slider->setValue(value);
        *label = new QLabel(row);
        (*label)->setMinimumWidth(48);
        rowLayout->addWidget(slider, 1);
        rowLayout->addWidget(*label);
        return std::pair{row, slider};
    };
    auto [speedRow, speedSlider] = makeSlider(70, 130, static_cast<int>(_service->Speed() * 100.0 + 0.5), &_speedLabel);
    _speedSlider = speedSlider;
    speakForm->addRow("Speaking speed:", speedRow);
    auto [volumeRow, volumeSlider] = makeSlider(0, 300, _service->VoiceVolumePercent(), &_volumeLabel);
    _volumeSlider = volumeSlider;
    speakForm->addRow("Voice volume:", volumeRow);
    auto [duckRow, duckSlider] = makeSlider(0, 100, _service->DuckPercent(), &_duckLabel);
    _duckSlider = duckSlider;
    speakForm->addRow("Turn the radio down by:", duckRow);
    _speedLabel->setText(QString("%1x").arg(_service->Speed(), 0, 'f', 2));
    _volumeLabel->setText(QString("%1%").arg(_service->VoiceVolumePercent()));
    _duckLabel->setText(QString("%1%").arg(_service->DuckPercent()));

    auto* testRow = new QWidget(speakGroup);
    auto* testLayout = new QHBoxLayout(testRow);
    testLayout->setContentsMargins(0, 0, 0, 0);
    _voiceStatus = new QLabel("Spoken translation is off.", testRow);
    auto* testButton = new QPushButton("Test voice", testRow);
    testLayout->addWidget(_voiceStatus, 1);
    testLayout->addWidget(testButton);
    speakForm->addRow(testRow);
    layout->addWidget(speakGroup);

    // Transmit translation.
    auto* txGroup = new QGroupBox("Transmit translation (speak English, transmit in another language)", central);
    KeepOutOfOptionsMenu(txGroup);   // nothing about transmitting is offered on the right-click menu
    auto* txForm = new QFormLayout(txGroup);
    auto* txNote = new QLabel(
        "Hold the button, speak in English, and let go. The program shows what it heard and the translation, and (unless you turn "
        "the check off) waits for you to press Transmit. Machine translation makes mistakes: read the result first, always identify "
        "your station yourself as your licence requires, and use only where your licence allows. Test on a dummy load.",
        txGroup);
    txNote->setWordWrap(true);
    txForm->addRow(txNote);

    _txLanguageCombo = new QComboBox(txGroup);
    for (const auto& language : hl2::translate::TxLanguages()) {
        _txLanguageCombo->addItem(QString::fromUtf8(language.name), QString::fromLatin1(language.code));
    }
    const int txLanguageIndex = _txLanguageCombo->findData(_service->TxLanguage());
    _txLanguageCombo->setCurrentIndex(txLanguageIndex >= 0 ? txLanguageIndex : 0);
    txForm->addRow("Transmit in:", _txLanguageCombo);
    _txVoiceCombo = new QComboBox(txGroup);
    txForm->addRow("Voice:", _txVoiceCombo);

    _txModelCombo = new QComboBox(txGroup);
    for (const auto& model : hl2::translate::TranslationModels()) {
        _txModelCombo->addItem(QString::fromUtf8(model.label), QString::fromLatin1(model.id));
    }
    const int txModelIndex = _txModelCombo->findData(_service->TxModelId());
    _txModelCombo->setCurrentIndex(txModelIndex >= 0 ? txModelIndex : 0);
    txForm->addRow("Translation model:", _txModelCombo);
    auto* txDownloadRow = new QWidget(txGroup);
    auto* txDownloadLayout = new QHBoxLayout(txDownloadRow);
    txDownloadLayout->setContentsMargins(0, 0, 0, 0);
    _txModelStatus = new QLabel(txDownloadRow);
    _txDownloadButton = new QPushButton("Download", txDownloadRow);
    txDownloadLayout->addWidget(_txModelStatus, 1);
    txDownloadLayout->addWidget(_txDownloadButton);
    txForm->addRow(txDownloadRow);
    _txProgress = new QProgressBar(txGroup);
    _txProgress->setRange(0, 100);
    _txProgress->hide();
    txForm->addRow(_txProgress);

    _txConfirmCheck = new QCheckBox("Ask me to check the translation before it is transmitted (recommended)", txGroup);
    _txConfirmCheck->setChecked(_service->TxConfirm());
    txForm->addRow(_txConfirmCheck);

    _speakButton = new QPushButton("Hold to speak (English)", txGroup);
    _speakButton->setMinimumHeight(48);
    txForm->addRow(_speakButton);
    _txHeardEdit = new QLineEdit(txGroup);
    _txHeardEdit->setReadOnly(true);
    _txHeardEdit->setPlaceholderText("What you said appears here");
    txForm->addRow("You said:", _txHeardEdit);
    _txTranslationEdit = new QPlainTextEdit(txGroup);
    _txTranslationEdit->setPlaceholderText("The translation appears here. You can correct it before transmitting.");
    _txTranslationEdit->setMaximumHeight(90);
    txForm->addRow("Will be sent:", _txTranslationEdit);

    auto* txButtons = new QWidget(txGroup);
    auto* txButtonsLayout = new QHBoxLayout(txButtons);
    txButtonsLayout->setContentsMargins(0, 0, 0, 0);
    _txSendButton = new QPushButton("Transmit this", txButtons);
    _txDiscardButton = new QPushButton("Discard", txButtons);
    _txRepeatButton = new QPushButton("Repeat last message", txButtons);
    _txStopButton = new QPushButton("STOP transmitting", txButtons);
    _txStopButton->setStyleSheet("background-color: #b3261e; color: white; font-weight: bold;");
    txButtonsLayout->addWidget(_txSendButton);
    txButtonsLayout->addWidget(_txDiscardButton);
    txButtonsLayout->addWidget(_txRepeatButton);
    txButtonsLayout->addStretch();
    txButtonsLayout->addWidget(_txStopButton);
    txForm->addRow(txButtons);
    _txStatus = new QLabel("Ready.", txGroup);
    _txStatus->setWordWrap(true);
    txForm->addRow(_txStatus);
    _txSendButton->setEnabled(false);
    _txDiscardButton->setEnabled(false);
    layout->addWidget(txGroup);
    FillTxVoices();

    _statusLabel = new QLabel("Captions are off.", central);
    layout->addWidget(_statusLabel);

    _captions = new QPlainTextEdit(central);
    _captions->setReadOnly(true);
    _captions->setMaximumBlockCount(2000);
    _captions->setMinimumHeight(190);
    _captions->setPlaceholderText("Captions appear here.");
    QFont font = _captions->font();
    font.setPointSize(font.pointSize() + 2);
    _captions->setFont(font);
    layout->addWidget(_captions, 1);

    auto* stationsLabel = new QLabel("Stations heard (callsigns found in the captions):", central);
    layout->addWidget(stationsLabel);
    _stationsList = new QListWidget(central);
    _stationsList->setMaximumHeight(92);
    layout->addWidget(_stationsList);
    auto* stationButtons = new QWidget(central);
    auto* stationButtonsLayout = new QHBoxLayout(stationButtons);
    stationButtonsLayout->setContentsMargins(0, 0, 0, 0);
    auto* logStationButton = new QPushButton("Log selected station...", stationButtons);
    auto* clearStationsButton = new QPushButton("Clear list", stationButtons);
    stationButtonsLayout->addWidget(logStationButton);
    stationButtonsLayout->addWidget(clearStationsButton);
    stationButtonsLayout->addStretch();
    layout->addWidget(stationButtons);
    connect(logStationButton, &QPushButton::clicked, this, [this] {
        auto* item = _stationsList->currentItem();
        if (!item) return;
        emit LogStationRequested(item->data(Qt::UserRole).toString(), item->data(Qt::UserRole + 1).toString());
    });
    connect(_stationsList, &QListWidget::itemDoubleClicked, this, [this](QListWidgetItem* item) {
        emit LogStationRequested(item->data(Qt::UserRole).toString(), item->data(Qt::UserRole + 1).toString());
    });
    connect(clearStationsButton, &QPushButton::clicked, this, [this] {
        _stationsList->clear();
        _stationsSeen.clear();
    });

    auto* buttonRow = new QWidget(central);
    auto* buttons = new QHBoxLayout(buttonRow);
    buttons->setContentsMargins(0, 0, 0, 0);
    auto* copyButton = new QPushButton("Copy all", buttonRow);
    auto* clearButton = new QPushButton("Clear", buttonRow);
    buttons->addStretch();
    buttons->addWidget(copyButton);
    buttons->addWidget(clearButton);
    layout->addWidget(buttonRow);
    // Nothing may force the page wider than the window: long drop-down entries are shortened in the closed box, status lines wrap.
    for (QComboBox* combo : central->findChildren<QComboBox*>()) {
        combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        combo->setMinimumContentsLength(24);
    }
    for (QLabel* label : {_modelStatus, _voiceModelStatus, _txModelStatus, _voiceStatus, _statusLabel}) label->setWordWrap(true);
    // Scrollable, so a short window never squeezes the controls.
    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(central);
    setCentralWidget(scroll);

    connect(_enableCheck, &QCheckBox::toggled, _service, &TranslationService::SetEnabled);
    connect(_modelCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        _service->SetModelId(_modelCombo->currentData().toString());
        RefreshModelState();
    });
    connect(_downloadButton, &QPushButton::clicked, this, [this] {
        if (_progress->isVisible()) {
            _service->CancelDownload();
            return;
        }
        _progress->setValue(0);
        _progress->show();
        _downloadButton->setText("Cancel");
        _modelCombo->setEnabled(false);
        _service->StartDownload(_modelCombo->currentData().toString());
    });
    connect(_speakCheck, &QCheckBox::toggled, _service, &TranslationService::SetSpeakEnabled);
    connect(_voiceModelCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        _service->SetVoiceModelId(_voiceModelCombo->currentData().toString());
        RefreshVoiceModelState();
    });
    connect(_voiceDownloadButton, &QPushButton::clicked, this, [this] {
        if (_voiceProgress->isVisible()) {
            _service->CancelVoiceDownload();
            return;
        }
        _voiceProgress->setRange(0, 100);
        _voiceProgress->setValue(0);
        _voiceProgress->show();
        _voiceDownloadButton->setText("Cancel");
        _voiceModelCombo->setEnabled(false);
        _service->StartVoiceDownload(_voiceModelCombo->currentData().toString());
    });
    connect(_voiceCombo, &QComboBox::currentIndexChanged, this,
            [this](int) { _service->SetVoiceId(_voiceCombo->currentData().toInt()); });
    connect(_speedSlider, &QSlider::valueChanged, this, [this](int value) {
        _speedLabel->setText(QString("%1x").arg(value / 100.0, 0, 'f', 2));
        _service->SetSpeed(value / 100.0);
    });
    connect(_volumeSlider, &QSlider::valueChanged, this, [this](int value) {
        _volumeLabel->setText(QString("%1%").arg(value));
        _service->SetVoiceVolumePercent(value);
    });
    connect(_duckSlider, &QSlider::valueChanged, this, [this](int value) {
        _duckLabel->setText(QString("%1%").arg(value));
        _service->SetDuckPercent(value);
    });
    connect(testButton, &QPushButton::clicked, _service, &TranslationService::SpeakSample);
    if (!_service->SpeechAvailable()) {
        _speakCheck->setEnabled(false);
        _voiceDownloadButton->setEnabled(false);
        testButton->setEnabled(false);
        _voiceStatus->setText("This build of the program does not include the speech engine.");
    }

    connect(_txLanguageCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        _service->SetTxLanguage(_txLanguageCombo->currentData().toString());
        FillTxVoices();
    });
    connect(_txVoiceCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        if (_txVoiceCombo->currentIndex() >= 0) _service->SetTxVoiceId(_txVoiceCombo->currentData().toInt());
    });
    connect(_txModelCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        _service->SetTxModelId(_txModelCombo->currentData().toString());
        RefreshTxModelState();
    });
    connect(_txDownloadButton, &QPushButton::clicked, this, [this] {
        if (_txProgress->isVisible()) {
            _service->CancelTxModelDownload();
            return;
        }
        _txProgress->setValue(0);
        _txProgress->show();
        _txDownloadButton->setText("Cancel");
        _txModelCombo->setEnabled(false);
        _service->StartTxModelDownload(_txModelCombo->currentData().toString());
    });
    connect(_txConfirmCheck, &QCheckBox::toggled, _service, &TranslationService::SetTxConfirm);
    connect(_speakButton, &QPushButton::pressed, _service, &TranslationService::BeginDictation);
    connect(_speakButton, &QPushButton::released, _service, &TranslationService::EndDictation);
    connect(_txSendButton, &QPushButton::clicked, this, [this] {
        const QString text = _txTranslationEdit->toPlainText().trimmed();
        if (text.isEmpty()) return;
        _txSendButton->setEnabled(false);
        _txDiscardButton->setEnabled(false);
        _service->ApproveTransmit(text);
    });
    connect(_txDiscardButton, &QPushButton::clicked, this, [this] {
        _service->DiscardTransmit();
        _txSendButton->setEnabled(false);
        _txDiscardButton->setEnabled(false);
        _txHeardEdit->clear();
        _txTranslationEdit->clear();
    });
    connect(_txRepeatButton, &QPushButton::clicked, _service, &TranslationService::RepeatLastTransmit);
    connect(_txStopButton, &QPushButton::clicked, _service, &TranslationService::StopTransmit);
    if (!_service->TransmitTranslationAvailable()) {
        _speakButton->setEnabled(false);
        _txDownloadButton->setEnabled(false);
        _txStatus->setText("This build of the program does not include transmit translation.");
    }

    connect(_languageCombo, &QComboBox::currentIndexChanged, this,
            [this](int) { _service->SetLanguage(_languageCombo->currentData().toString()); });
    connect(_modeCombo, &QComboBox::currentIndexChanged, this,
            [this](int) { _service->SetTranslateToEnglish(_modeCombo->currentData().toBool()); });
    connect(_threadsSpin, &QSpinBox::valueChanged, _service, &TranslationService::SetThreads);
    connect(copyButton, &QPushButton::clicked, this, [this] { QApplication::clipboard()->setText(_captions->toPlainText()); });
    connect(clearButton, &QPushButton::clicked, _captions, &QPlainTextEdit::clear);

    if (!_service->RecognizerAvailable()) {
        _enableCheck->setEnabled(false);
        _downloadButton->setEnabled(false);
        _statusLabel->setText("This build of the program does not include the speech recogniser.");
    }
}

void TranslationWindow::RefreshModelState() {
    const QString id = _modelCombo->currentData().toString();
    const bool installed = _service->ModelInstalled(id);
    _modelStatus->setText(installed ? "Installed." : "Not downloaded yet.");
    _downloadButton->setVisible(!installed || _progress->isVisible());
}

void TranslationWindow::AddStationsFrom(const QString& text, const QString& language) {
    Q_UNUSED(language);
    const auto calls = hl2::logbook::FindCallsigns(text.toStdString());
    if (calls.empty()) return;
    QSettings settings;
    const bool hasHome = settings.contains("stats/homeLat") && settings.contains("stats/homeLon");
    const double homeLat = settings.value("stats/homeLat").toDouble();
    const double homeLon = settings.value("stats/homeLon").toDouble();
    const QDateTime now = QDateTime::currentDateTime();
    // Entries older than the 10-minute "already listed" window can never suppress anything again: drop them so the map cannot grow for ever.
    for (auto it = _stationsSeen.begin(); it != _stationsSeen.end();) {
        if (it->secsTo(now) >= 600) it = _stationsSeen.erase(it);
        else ++it;
    }
    for (const auto& call : calls) {
        const QString callText = QString::fromStdString(call);
        const auto seen = _stationsSeen.find(callText);
        if (seen != _stationsSeen.end() && seen->secsTo(now) < 600) continue; // the same station within 10 minutes: already listed
        _stationsSeen[callText] = now;

        QString line = now.toString("HH:mm:ss") + "   " + callText;
        const auto country = hl2::logbook::LookupCountry(call, std::nullopt);
        if (country) line += "  -  " + QString::fromStdString(*country);
        if (hasHome) {
            if (const auto where = hl2::logbook::LookupLatLon(call, std::nullopt)) {
                const double km = hl2::logbook::HaversineKm(homeLat, homeLon, where->first, where->second);
                const double bearing = hl2::logbook::InitialBearingDeg(homeLat, homeLon, where->first, where->second);
                line += QString("  -  %1 km, beam %2\xC2\xB0").arg(qRound(km)).arg(qRound(bearing) % 360);
            }
        }
        auto* item = new QListWidgetItem(line);
        item->setData(Qt::UserRole, callText);
        item->setData(Qt::UserRole + 1, "Heard via Live Translation captions");
        _stationsList->insertItem(0, item);
        while (_stationsList->count() > 50) delete _stationsList->takeItem(_stationsList->count() - 1);
    }
}

QStringList TranslationWindow::CaptionLines(int newest) const {
    QStringList lines;
    for (QTextBlock block = _captions->document()->lastBlock(); block.isValid() && lines.size() < newest; block = block.previous()) {
        if (!block.text().trimmed().isEmpty()) lines.prepend(block.text());
    }
    return lines;
}
bool TranslationWindow::CaptionsOn() const { return _enableCheck->isChecked(); }
void TranslationWindow::ToggleCaptions() { _enableCheck->click(); }

void TranslationWindow::OnCaption(const QString& time, const QString& language, const QString& text, double audioSeconds,
                                  double processingSeconds, const QString& original, bool uncertain) {
    Q_UNUSED(audioSeconds);
    Q_UNUSED(processingSeconds);
    QString prefix = "[" + time + "]" + (uncertain ? " ?" : "");
    if (!language.isEmpty()) {
        prefix += " (" + QString::fromStdString(hl2::translate::LanguageName(language.toStdString())) + ")";
    }
    QString line = prefix + "  " + text;
    // When the text is a translation, show what was actually said underneath it, so a doubtful translation can be judged.
    if (!original.isEmpty()) line += "\n        said: " + original;
    _captions->appendPlainText(line);
    AddStationsFrom(text, language);
    if (!original.isEmpty()) AddStationsFrom(original, language);
}

void TranslationWindow::OnStatus(const QString& text, bool failed) {
    _statusLabel->setText(text);
    _statusLabel->setStyleSheet(failed ? "color: #d9483b;" : QString());
}

void TranslationWindow::OnDownloadProgress(qint64 received, qint64 total) {
    if (total > 0) _progress->setValue(static_cast<int>(received * 100 / total));
    _statusLabel->setText(QString("Downloading... %1 MB").arg(received / (1024 * 1024)));
}

void TranslationWindow::OnDownloadFinished(bool ok, const QString& message) {
    _progress->hide();
    _downloadButton->setText("Download");
    _modelCombo->setEnabled(true);
    _statusLabel->setText(message);
    _statusLabel->setStyleSheet(ok ? QString() : "color: #d9483b;");
    RefreshModelState();
}

void TranslationWindow::RefreshVoiceModelState() {
    const QString id = _voiceModelCombo->currentData().toString();
    const bool installed = _service->VoiceModelInstalled(id);
    _voiceModelStatus->setText(installed ? "Installed." : "Not downloaded yet.");
    _voiceDownloadButton->setVisible(!installed || _voiceProgress->isVisible());
}

void TranslationWindow::OnVoiceStatus(const QString& text, bool failed) {
    _voiceStatus->setText(text);
    _voiceStatus->setStyleSheet(failed ? "color: #d9483b;" : QString());
}

void TranslationWindow::OnVoiceDownloadProgress(qint64 received, qint64 total) {
    if (total > 0) {
        _voiceProgress->setRange(0, 100);
        _voiceProgress->setValue(static_cast<int>(received * 100 / total));
        _voiceStatus->setText(QString("Downloading the voice... %1 MB").arg(received / (1024 * 1024)));
    } else {
        _voiceProgress->setRange(0, 0); // unpacking: no measurable progress
    }
}

void TranslationWindow::OnVoiceDownloadFinished(bool ok, const QString& message) {
    _voiceProgress->hide();
    _voiceProgress->setRange(0, 100);
    _voiceDownloadButton->setText("Download");
    _voiceModelCombo->setEnabled(true);
    _voiceStatus->setText(message);
    _voiceStatus->setStyleSheet(ok ? QString() : "color: #d9483b;");
    RefreshVoiceModelState();
}

void TranslationWindow::FillTxVoices() {
    QSignalBlocker blocker(_txVoiceCombo);
    _txVoiceCombo->clear();
    const QString language = _txLanguageCombo->currentData().toString();
    for (const auto& voice : hl2::translate::VoicesForLanguage(language.toStdString())) {
        _txVoiceCombo->addItem(QString::fromUtf8(voice.label), voice.speakerId);
    }
    const int index = _txVoiceCombo->findData(_service->TxVoiceId());
    _txVoiceCombo->setCurrentIndex(index >= 0 ? index : 0);
}

void TranslationWindow::RefreshTxModelState() {
    const QString id = _txModelCombo->currentData().toString();
    const bool installed = _service->TxModelInstalled(id);
    _txModelStatus->setText(installed ? "Installed." : "Not downloaded yet.");
    _txDownloadButton->setVisible(!installed || _txProgress->isVisible());
}

void TranslationWindow::OnTxStatus(const QString& text, bool failed) {
    _txStatus->setText(text);
    _txStatus->setStyleSheet(failed ? "color: #d9483b;" : QString());
}

void TranslationWindow::OnTxTranslated(const QString& heard, const QString& translated, bool needsConfirmation) {
    _txHeardEdit->setText(heard);
    _txTranslationEdit->setPlainText(translated);
    _txSendButton->setEnabled(needsConfirmation);
    _txDiscardButton->setEnabled(needsConfirmation);
    if (!needsConfirmation) _txStatus->setText("Sending...");
}

void TranslationWindow::OnTxDictationChanged(bool recording) {
    _speakButton->setText(recording ? "LISTENING - let go when you have finished" : "Hold to speak (English)");
    _speakButton->setStyleSheet(recording ? "background-color: #b3261e; color: white; font-weight: bold;" : QString());
    if (recording) {
        _txHeardEdit->clear();
        _txTranslationEdit->clear();
        _txSendButton->setEnabled(false);
        _txDiscardButton->setEnabled(false);
    }
}

void TranslationWindow::OnTxTransmitState(const QString& text) {
    const bool transmitting = text == "TRANSMITTING";
    _txStatus->setText(transmitting ? "TRANSMITTING the translation..." : text);
    _txStatus->setStyleSheet(transmitting ? "color: #ffffff; background-color: #b3261e; font-weight: bold;" : QString());
}

void TranslationWindow::OnTxModelDownloadProgress(qint64 received, qint64 total) {
    if (total > 0) _txProgress->setValue(static_cast<int>(received * 100 / total));
    _txStatus->setText(QString("Downloading the translation model... %1 MB").arg(received / (1024 * 1024)));
}

void TranslationWindow::OnTxModelDownloadFinished(bool ok, const QString& message) {
    _txProgress->hide();
    _txDownloadButton->setText("Download");
    _txModelCombo->setEnabled(true);
    _txStatus->setText(message);
    _txStatus->setStyleSheet(ok ? QString() : "color: #d9483b;");
    RefreshTxModelState();
}

void TranslationWindow::closeEvent(QCloseEvent* event) {
    QSettings().setValue("translationWindow/geometry", saveGeometry());
    QMainWindow::closeEvent(event);
}

} // namespace hl2::gui
