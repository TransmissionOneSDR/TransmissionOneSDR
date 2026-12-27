#include "translation_service.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QSettings>
#include <QTimer>
#include <QStandardPaths>

#include <span>
#include <QCoreApplication>
#include <thread>

#include "hl2/translate/live_translator.hpp"
#include "hl2/logbook/callsign_finder.hpp"
#include "hl2/logbook/dxcc_lookup.hpp"
#include "hl2/translate/model_catalog.hpp"
#include "hl2/translate/note_dictator.hpp"
#include "hl2/translate/sherpa_recognizer.hpp"
#include "hl2/translate/speech_speaker.hpp"
#include "hl2/translate/speech_synthesizer.hpp"
#include "hl2/translate/text_translator.hpp"
#include "hl2/translate/transmit_translator.hpp"
#include "hl2/translate/voice_catalog.hpp"
#include "hl2/translate/whisper_recognizer.hpp"

namespace hl2::gui {

namespace {

// Windows: its own tar, so that nothing else of that name is picked up. Linux: the system's, from the usual places.
QString TarProgram() {
#ifdef _WIN32
    return QStandardPaths::findExecutable("tar", {QString::fromLatin1(qgetenv("SystemRoot")) + "/System32"});
#else
    return QStandardPaths::findExecutable("tar", {"/usr/bin", "/bin"});
#endif
}

// Shown when a finished download does not match the published SHA-256 of that file (see download_checksum.hpp): the file is discarded.
constexpr const char* kChecksumFailedText =
    "The download did not match its published checksum, so it was discarded (damaged in transit, or changed at the source). Please try again.";

constexpr const char* kModelKey = "translation/model";
constexpr const char* kLanguageKey = "translation/language";
constexpr const char* kTranslateKey = "translation/toEnglish";
constexpr const char* kThreadsKey = "translation/threads";
constexpr const char* kHamGlossaryKey = "translation/hamGlossary";
constexpr const char* kSpeakKey = "translation/speak";
constexpr const char* kVoiceModelKey = "translation/voiceModel";
constexpr const char* kVoiceKey = "translation/voice";
constexpr const char* kSpeedKey = "translation/speed";
constexpr const char* kVoiceVolumeKey = "translation/voiceVolume";
constexpr const char* kDuckKey = "translation/duckPercent";
constexpr const char* kTxModelKey = "translation/txModel";
constexpr const char* kTxLanguageKey = "translation/txLanguage";
constexpr const char* kTxConfirmKey = "translation/txConfirm";

// Same "at least 90% of the expected download size" convention
// StartDownload's own completion check already uses (see its own remarks)
// - shared here so ModelInstalled/TxModelInstalled/VoiceModelInstalled all
// compare against each model's REAL expected size instead of one flat
// threshold that doesn't distinguish a 142MB model from a 574MB one. A
// flat "over 10MB" check can't tell a genuinely complete small model apart
// from a large model's file that died a few seconds into an interrupted
// download.
bool FileIsAtLeast(const QString& path, int approxMegabytes) {
    return QFileInfo(path).size() >= static_cast<qint64>(approxMegabytes) * 1024 * 1024 * 9 / 10;
}

// A code-review audit (2026-10-02) flagged this service's ~20 settings as
// each hand-wired with its own QSettings key constant + getter + setter,
// duplicating the pattern settings_window.hpp's PersistCheck/PersistSpin/
// etc. already cover for widget-bound settings. Investigating that
// suggestion directly (rather than forcing it through): those Persist*
// helpers bind straight to a widget, which doesn't fit here - this
// service's settings must be readable before the Settings window has ever
// been opened (e.g. SeedDefaultSettingsOnFirstLaunch, or TTS playback
// triggered independent of the window). The SETTERS below also genuinely
// resist a shared abstraction: each has its own real side effects (an
// emitted signal, a conditional Restart(), pushing a live value into
// _translator) beyond the one-line QSettings().setValue(...) call, so
// forcing them through a generic property type would trade an explicit,
// readable line for an indirect one with no real duplication removed. The
// GETTERS, by contrast, genuinely are uniform - "read this key, with this
// default, as this type" - so that's the one actual piece of duplication
// worth collapsing.
template <typename T>
T GetSetting(const QString& key, T defaultValue) {
    return QSettings().value(key, defaultValue).template value<T>();
}
} // namespace

TranslationService::TranslationService(QObject* parent) : QObject(parent), _network(new QNetworkAccessManager(this)) {
    // Remember the latest status of each part, so the window (created later, on demand) can show the true state.
    connect(this, &TranslationService::StatusChanged, this, [this](const QString& text, bool failed) {
        _lastStatus = {text, failed};
        Log("captions: " + text);
    });
    connect(this, &TranslationService::VoiceStatusChanged, this, [this](const QString& text, bool failed) {
        _lastVoiceStatus = {text, failed};
        Log("voice: " + text);
    });
    connect(this, &TranslationService::TxStatusChanged, this, [this](const QString& text, bool failed) {
        _lastTxStatus = {text, failed};
        Log("transmit: " + text);
    });
    // Captions are always off when the program starts (2026-12-10, user): the models take several GB, so they load only when asked for.
    QSettings settings;
    _audioWatch = new QTimer(this);
    _audioWatch->setInterval(4000);
    connect(_audioWatch, &QTimer::timeout, this, &TranslationService::CheckAudioFlow);
    _audioWatch->start();
    _restartTimer = new QTimer(this);
    _restartTimer->setSingleShot(true);
    _restartTimer->setInterval(600);
    connect(_restartTimer, &QTimer::timeout, this, [this] { Restart(); });
    ApplyVoiceSettings();
    _voiceIdleTimer = new QTimer(this);
    _voiceIdleTimer->setInterval(1000);
    connect(_voiceIdleTimer, &QTimer::timeout, this, &TranslationService::CheckVoiceIdle);
    _voiceIdleTimer->start();
    _translateMode.store(TranslateToEnglish());
    if (settings.value(kSpeakKey, false).toBool() && SpeechAvailable() && VoiceModelInstalled(VoiceModelId())) SetSpeakEnabled(true);
}

TranslationService::~TranslationService() {
    CancelDownload();
    CancelVoiceDownload();
    CancelTxModelDownload();
    CancelDictation();
    CancelNoteDictation();
    _noteDictator.reset();
    { auto tx = _tx.exchange(nullptr); tx.reset(); }
    Stop(true); // joins the worker thread
    StopSpeaker(true);
}

bool TranslationService::RecognizerAvailable() const { return hl2::translate::WhisperAvailable(); }

QString TranslationService::ModelsFolder() const {
    return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/models";
}

QString TranslationService::ModelFilePath(const QString& modelId) const {
    const auto& model = hl2::translate::FindWhisperModel(modelId.toStdString());
    // Parakeet / Canary arrive as an archive that unpacks to a folder; that folder is what the recogniser loads.
    if (hl2::translate::IsArchiveModel(model)) return ModelsFolder() + "/asr/" + QString::fromLatin1(model.unpackFolder);
    return QString::fromStdString(hl2::translate::WhisperModelPath(ModelsFolder().toStdString(), model));
}

QString TranslationService::ModelDownloadPath(const QString& modelId) const {
    const auto& model = hl2::translate::FindWhisperModel(modelId.toStdString());
    if (hl2::translate::IsArchiveModel(model)) return ModelsFolder() + "/asr/" + QString::fromLatin1(model.fileName);
    return ModelFilePath(modelId);
}

bool TranslationService::ModelInstalled(const QString& modelId) const {
    const auto& model = hl2::translate::FindWhisperModel(modelId.toStdString());
    if (hl2::translate::IsArchiveModel(model)) {
        const QDir folder(ModelFilePath(modelId));
        // Since 2026-12-26 the Parakeet downloads keep the encoder's bulk in a second file; the earlier single-file layout still counts.
        const QString marker = folder.filePath(QString::fromLatin1(model.markerFile));
        const bool split = QFileInfo::exists(marker) && FileIsAtLeast(folder.filePath("encoder.int8.weights"), model.markerMegabytes);
        return (split || FileIsAtLeast(marker, model.markerMegabytes)) && folder.exists("tokens.txt");
    }
    return FileIsAtLeast(ModelFilePath(modelId), model.approxMegabytes);
}

QString TranslationService::ModelId() const {
    QSettings settings;
    if (settings.contains(kModelKey)) return settings.value(kModelKey).toString();
    // Nothing chosen yet: the large model is by far the most accurate and, with a graphics card (Vulkan), runs faster
    // than real time (about 0.4 s for 8 s of speech on an RTX 3060), so use it when it has been downloaded.
    return ModelInstalled("large-v3-turbo-q5") ? "large-v3-turbo-q5" : "small";
}
QString TranslationService::Language() const { return GetSetting(kLanguageKey, QString("auto")); }
bool TranslationService::TranslateToEnglish() const { return GetSetting(kTranslateKey, true); }
bool TranslationService::HamGlossary() const { return GetSetting(kHamGlossaryKey, true); }
int TranslationService::Threads() const { return GetSetting(kThreadsKey, 0); }

QString TranslationService::LogFilePath() const {
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/translation.log";
}

void TranslationService::Log(const QString& line) {
    std::lock_guard lock(_logMutex);
    const QString path = LogFilePath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile file(path);
    if (file.size() > 256 * 1024) { QFile::remove(path + ".old"); file.rename(path + ".old"); }
    if (!file.open(QIODevice::Append | QIODevice::Text)) return;
    file.write((QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss  ") + line + "\n").toUtf8());
}

void TranslationService::PushRxAudio(const float* samples, std::size_t count) {
    _rxSamples.fetch_add(static_cast<long long>(count), std::memory_order_relaxed);
    if (auto translator = _translator.load()) translator->PushAudio48k(std::span<const float>(samples, count));
}

void TranslationService::Stop(bool wait) {
    auto old = _translator.exchange(nullptr);
    if (!old) return;
    if (wait) {
        old.reset();
    } else {
        std::thread([old = std::move(old)]() mutable { old.reset(); }).detach();
    }
}

// A change to a setting that needs the pipeline rebuilt (model, mode, threads, glossary). Several changes in quick succession (stepping
// the thread count, flicking through the model list) used to tear the pipeline down and reload the models once per click, and each
// reload leaves captions dead for several seconds - so wait until the changes stop, then rebuild once.
void TranslationService::ScheduleRestart() {
    if (_restartTimer) _restartTimer->start();   // restarts the countdown on every change
    else Restart();
}

// Tears the old pipeline down completely BEFORE the new one is built (2026-10-10, user: "sometimes when making any changes to it it stops
// translations"). The old pipeline used to be destroyed on a background thread while the new one was already loading its models and
// reusing the shared translation model, so two pipelines overlapped: the old one's late status and caption events overwrote the new one's
// ("Listening" shown while it was still loading), and the speech and translation models could be loaded twice at once. Now the new pipeline
// is only built once the old one is gone, and anything the old one says after it was replaced is ignored (see _restartGeneration).
void TranslationService::Restart(bool waitForOld) {
    if (_restartTimer) _restartTimer->stop();   // a restart now makes any pending delayed one pointless
    const int generation = ++_restartGeneration;
    _noAudioWarned = false;
    _silentTicks = 0;
    auto old = _translator.exchange(nullptr);
    if (!_enabled) {
        if (old) std::thread([old = std::move(old)]() mutable { old.reset(); }).detach();
        emit StatusChanged("Captions are off.", false);
        return;
    }
    if (!old || !waitForOld) {
        // Nothing to wait for - or the old worker is stuck (watchdog), where waiting for it would mean never restarting at all.
        if (old) std::thread([old = std::move(old)]() mutable { old.reset(); }).detach();
        BuildPipeline(generation);
        return;
    }
    emit StatusChanged("Applying your change...", false);
    QPointer<TranslationService> self(this);
    std::thread([self, generation, old = std::move(old)]() mutable {
        old.reset();   // waits for the old worker to finish its current utterance
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, generation] {
            if (self && generation == self->_restartGeneration.load()) self->BuildPipeline(generation);
        }, Qt::QueuedConnection);
    }).detach();
}

void TranslationService::BuildPipeline(int generation) {
    if (!_enabled) return;
    if (!RecognizerAvailable()) {
        emit StatusChanged("This build of the program does not include the speech recogniser.", true);
        return;
    }
    const QString modelId = ModelId();
    if (!ModelInstalled(modelId)) {
        emit StatusChanged("Download the speech model first (see the Speech model section).", true);
        return;
    }

    const std::string path = ModelFilePath(modelId).toStdString();
    const int threads = Threads();
    Log(QString("captions: starting (speech model %1, %2, %3 threads)")
            .arg(modelId, TranslateToEnglish() ? "translating to English" : "transcribing only")
            .arg(threads));

    hl2::translate::LiveTranslator::Options options;
    options.task = TranslateToEnglish() ? hl2::translate::TranscribeTask::TranslateToEnglish
                                        : hl2::translate::TranscribeTask::Transcribe;
    options.languageHint = Language().toStdString();
    options.radioGlossary = HamGlossary();
    options.onDiagnostic = [this](const std::string& line) { Log(QString::fromStdString(line)); };
    options.onTranslatorUnhealthy = [this] {
        // The shared model (and its cache) failed repeatedly: forget it so the pipeline loads a fresh copy.
        std::lock_guard lock(_sharedTranslatorMutex);
        _sharedTranslator.reset();
        _sharedTranslatorPath.clear();
    };

    // Receive translation goes through the translation model (TranslateGemma) when it has been downloaded: the speech model only
    // transcribes, which it does reliably, and the text is then translated. Without it the speech model's own translate mode is used.
    // TextTranslationAvailable(), not TransmitTranslationAvailable() (2026-10-02 fix) - the latter also
    // requires SpeechSynthesisAvailable(), which is about the TTS voice used for the SEPARATE transmit
    // path (BeginDictation, below) and has nothing to do with whether receive captions can use the
    // downloaded translation model. The old check silently fell back to the speech model's own weaker
    // translate mode on any machine with Whisper + the translation model but no TTS voice installed.
    hl2::translate::LiveTranslator::TextTranslatorFactory translatorFactory;
    if (TranslateToEnglish() && hl2::translate::TextTranslationAvailable() && TxModelInstalled(TxModelId())) {
        const std::string translatorPath = (TxModelFolder() + "/" + QString::fromLatin1(hl2::translate::FindTranslationModel(TxModelId().toStdString()).fileName)).toStdString();
        translatorFactory = [this, translatorPath, threads](std::string& error) { return SharedTranslator(translatorPath, threads, error); };
    }

    // Translate to English is chosen but no translation model can be used (not downloaded, or not built in): the speech model alone cannot
    // translate reliably, so the captions stay in the language spoken. Say so in the status line instead of leaving the operator to guess.
    const bool translationModelMissing = TranslateToEnglish() && !translatorFactory;
    _translateMode.store(TranslateToEnglish());
    auto translator = std::make_shared<hl2::translate::LiveTranslator>(
        [path, threads, modelId](std::string& error) {
            return hl2::translate::LoadSpeechRecognizer(hl2::translate::FindWhisperModel(modelId.toStdString()), path, threads, error);
        },
        [this, generation](const hl2::translate::CaptionEvent& event) {
            if (generation != _restartGeneration.load()) return;   // a pipeline that has been replaced says nothing more
            const QString time = QDateTime::fromSecsSinceEpoch(
                                     std::chrono::duration_cast<std::chrono::seconds>(event.at.time_since_epoch()).count())
                                     .toString("HH:mm:ss");
            RememberCaption(QString::fromStdString(event.text), QString::fromStdString(event.originalText));
            emit CaptionReady(time, QString::fromStdString(event.language), QString::fromStdString(event.text),
                              event.audioSeconds, event.processingSeconds, QString::fromStdString(event.originalText), event.uncertain);
            // Spoken translation: speak what was captioned, but only when it is English (translated, or spoken in English).
            // A doubtful caption is shown (marked "?") but never read aloud: speaking it would make a guess sound like a fact.
            // The operator may ask for doubtful lines too (2026-12-08). Each line's fate goes in the log, to tell why one was silent.
            if (_speakEnabled.load()) {
                const QString line = QString::fromStdString(event.text).left(80);
                auto speaker = _speaker.load();
                if (!_translateMode.load() && event.language != "en") {
                    Log("voice: not read, not English: " + line);
                } else if (event.uncertain && !QSettings().value("translation/speakDoubtful", false).toBool()) {
                    Log(QString("voice: not read, doubtful (sureness %1): %2").arg(event.confidence, 0, 'f', 2).arg(line));
                } else if (!speaker) {
                    Log("voice: not read, no voice loaded: " + line);
                } else {
                    speaker->Speak(event.text);
                    Log(QString("voice: to be read (%1 skipped so far because the voice was behind): %2").arg(speaker->Dropped()).arg(line));
                }
            }
        },
        [this, generation, translationModelMissing](hl2::translate::TranslatorState state, const std::string& detail) {
            if (generation != _restartGeneration.load()) return;
            using S = hl2::translate::TranslatorState;
            if (state == S::Stopped) return;
            QString text = QString::fromStdString(detail);
            if (translationModelMissing && state == S::Listening) {
                text += " - NOT TRANSLATING: the translation model is not downloaded, so captions stay in the language spoken. Download it under Transmit > Translation model (below).";
            }
            emit StatusChanged(text, state == S::Failed);
        },
        options, translatorFactory);
    _translator.store(translator);
}

// Captions can say "Listening" and still never produce anything because no receive audio reaches them (the radio is not
// connected, or the receiver is muted). Say so, instead of leaving the window looking as if it were about to work.
void TranslationService::CheckAudioFlow() {
    const long long seen = _rxSamples.load(std::memory_order_relaxed);
    const bool flowing = seen != _lastWatchedSamples;
    _lastWatchedSamples = seen;

    // Nothing is using the captions when no receiver audio reaches them (radio disconnected, or FreeDV has the audio): after five minutes
    // switch them off, which unloads the models. Longer than the longest transmission, so a long over cannot trip it.
    constexpr int kSilentTicksBeforeOff = 5 * 60 / 4;   // this runs every 4 s
    _unusedTicks = (_enabled && !flowing) ? _unusedTicks + 1 : 0;
    if (_unusedTicks >= kSilentTicksBeforeOff) {
        SetEnabled(false);
        emit StatusChanged("Captions switched off: no receiver audio for 5 minutes. Tick captions to start them again.", false);
        return;
    }

    const auto translator = _translator.load();
    using S = hl2::translate::TranslatorState;
    // A speech or translation model that hangs leaves the single worker stuck on one utterance for ever: every later one is dropped
    // and captions silently stop. Rebuild the pipeline when one job has been running implausibly long.
    // 2026-10-08 (user: captions sometimes stop for no reason and only an app restart brings them back): the translation model is SHARED
    // between pipelines through a weak pointer, and the stuck worker still holds it, so a plain Restart() handed the new pipeline the same
    // wedged model - it then hung on it too, and only quitting the program cleared it. Forget the shared model first so the restart loads a
    // fresh one (the stuck thread keeps its own copy and is left to finish or leak). The limit is also 60 s, not 90.
    if (_enabled && translator && translator->BusySeconds() > 60.0) {
        Log("captions: the worker has been stuck on one utterance for over 60 seconds - dropping the shared translation model and restarting captions");
        {
            std::lock_guard lock(_sharedTranslatorMutex);
            _sharedTranslator.reset();
            _sharedTranslatorPath.clear();
        }
        Restart(/*waitForOld=*/false);   // the stuck worker may never finish, so do not wait for it
        emit StatusChanged("Captions stopped responding and were restarted.", false);
        return;
    }
    if (!_enabled || !translator || (translator->State() != S::Listening && translator->State() != S::Processing)) {
        _silentTicks = 0;
        return;
    }
    if (flowing) {
        _silentTicks = 0;
        if (_noAudioWarned) {
            _noAudioWarned = false;
            emit StatusChanged("Listening", false);
        }
        return;
    }
    if (++_silentTicks >= 2 && !_noAudioWarned) {
        _noAudioWarned = true;
        emit StatusChanged("Listening - but no receiver audio is arriving. Connect the radio, and check that receiver 1 is not muted.", false);
    }
}

void TranslationService::SetEnabled(bool enabled) {
    _enabled = enabled;
    _unusedTicks = 0;
    Restart();
    // 2026-12-03 (user: translation turned off must not keep running in the background): off unloads the speaking voice (unless spot
    // speech wants it) and the transmit translation models as well as the captions; on brings the voice back if it is ticked.
    if (!enabled) {
        ReleaseTransmitTranslator();
        if (_speakEnabled.load() && !QSettings().value("rx/spotAnnounceEnabled", false).toBool() && _speaker.load()) {
            StopSpeaker();
            emit VoiceStatusChanged("Spoken translation is waiting: it starts again when captions are switched on.", false);
        }
    } else if (_speakEnabled.load() && !_speaker.load()) {
        StartSpeaker();
    }
    emit EnabledChanged(_enabled);
}

void TranslationService::SetModelId(const QString& modelId) {
    QSettings().setValue(kModelKey, modelId);
    if (_enabled) ScheduleRestart();
}

void TranslationService::SetLanguage(const QString& languageCode) {
    QSettings().setValue(kLanguageKey, languageCode);
    if (auto translator = _translator.load()) translator->SetLanguageHint(languageCode.toStdString());
}

void TranslationService::SetTranslateToEnglish(bool translate) {
    _translateMode.store(translate);
    QSettings().setValue(kTranslateKey, translate);
    // The pipeline is built differently for each mode (with or without the translation model), so rebuild it.
    if (_enabled) ScheduleRestart();
}

void TranslationService::SetHamGlossary(bool on) {
    QSettings().setValue(kHamGlossaryKey, on);
    if (_enabled) ScheduleRestart(); // the pipeline's options are fixed when it is built
}

void TranslationService::SetThreads(int threads) {
    QSettings().setValue(kThreadsKey, threads);
    if (_enabled) ScheduleRestart(); // the thread count is fixed when the model is loaded
}

void TranslationService::StartDownload(const QString& modelId) {
    if (_reply) return;
    const auto& model = hl2::translate::FindWhisperModel(modelId.toStdString());
    const QString finalPath = ModelDownloadPath(modelId);
    QDir().mkpath(QFileInfo(finalPath).absolutePath());

    _partFile = std::make_unique<QFile>(finalPath + ".part");
    if (!_partFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        emit DownloadFinished(false, "Could not create the file " + finalPath + ".part");
        _partFile.reset();
        return;
    }

    QNetworkRequest request{QUrl(QString::fromLatin1(model.url))};
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    _downloadingId = modelId;
    _modelChecksum.Reset();
    _reply = _network->get(request);

    connect(_reply, &QNetworkReply::readyRead, this, [this] {
        if (!_reply || !_partFile) return;
        const QByteArray chunk = _reply->readAll();
        _modelChecksum.Add(chunk);
        _partFile->write(chunk);
    });
    connect(_reply, &QNetworkReply::downloadProgress, this,
            [this](qint64 received, qint64 total) { emit DownloadProgress(received, total); });
    connect(_reply, &QNetworkReply::finished, this, [this, finalPath, modelId, isArchive = hl2::translate::IsArchiveModel(model), minMegabytes = model.approxMegabytes, expectedSha = model.sha256] {
        QNetworkReply* reply = _reply;
        if (!reply) return;
        const bool ok = reply->error() == QNetworkReply::NoError;
        const QString errorText = reply->errorString();
        if (_partFile) {
            if (ok) {
                const QByteArray tail = reply->readAll();
                _modelChecksum.Add(tail);
                _partFile->write(tail);
            }
            _partFile->close();
        }
        const bool checksumOk = !ok || DownloadChecksum::Matches(_modelChecksum.Hex(), expectedSha);
        const qint64 size = _partFile ? QFileInfo(_partFile->fileName()).size() : 0;
        const bool bigEnough = size >= static_cast<qint64>(minMegabytes) * 1024 * 1024 * 9 / 10;
        if (ok && bigEnough && checksumOk) {
            QFile::remove(finalPath);
            const bool renamed = _partFile->rename(finalPath);
            if (renamed && isArchive) {
                UnpackSpeechModel(finalPath, modelId);
            } else {
                emit DownloadFinished(renamed, renamed ? "Model downloaded." : "Could not save the model file.");
            }
        } else {
            if (_partFile) QFile::remove(_partFile->fileName());
            emit DownloadFinished(false, !ok ? "Download failed: " + errorText
                                  : !checksumOk ? QString(kChecksumFailedText)
                                                : QString("The download was incomplete."));
        }
        _partFile.reset();
        reply->deleteLater();
        _reply = nullptr;
        _downloadingId.clear();
        if (_enabled && ok) Restart();
    });
}

void TranslationService::UnpackSpeechModel(const QString& archive, const QString& modelId) {
    // Same approach as the voice: the tar program that ships with Windows 10 and later reads .tar.bz2.
    emit DownloadProgress(0, 0);
    auto* unpack = new QProcess(this);
    unpack->setProgram(TarProgram());
    unpack->setArguments({"-xjf", archive, "-C", QFileInfo(archive).absolutePath()});
    connect(unpack, &QProcess::finished, this, [this, unpack, archive, modelId](int exitCode, QProcess::ExitStatus) {
        const bool installed = exitCode == 0 && ModelInstalled(modelId);
        QFile::remove(archive);
        unpack->deleteLater();
        emit DownloadFinished(installed, installed ? "Model downloaded." : "The speech model could not be unpacked.");
        if (_enabled && installed) Restart();
    });
    connect(unpack, &QProcess::errorOccurred, this, [this, unpack](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        unpack->deleteLater();
        emit DownloadFinished(false, "The unpacking program (tar) could not be started.");
    });
    unpack->start();
}

void TranslationService::CancelDownload() {
    if (_reply) _reply->abort(); // triggers finished() with an error, which cleans up the partial file
}

// ==== Spoken translation ===================================================================================================

bool TranslationService::SpeechAvailable() const { return hl2::translate::SpeechSynthesisAvailable(); }

QString TranslationService::VoiceModelFolder(const QString& voiceModelId) const {
    const auto& model = hl2::translate::FindTtsModel(voiceModelId.toStdString());
    return ModelsFolder() + "/tts/" + QString::fromLatin1(model.folderName);
}

bool TranslationService::VoiceModelInstalled(const QString& voiceModelId) const {
    const auto& model = hl2::translate::FindTtsModel(voiceModelId.toStdString());
    const QDir folder(VoiceModelFolder(voiceModelId));
    // modelFileApproxMegabytes, NOT approxMegabytes - see TtsModelInfo's own
    // header remarks (voice_catalog.hpp) for the real bug this fixed: the
    // archive's own download size also includes dictionaries/lexicons/
    // voices.bin bundled alongside the model file, so it was always larger
    // than the model file alone, making this check fail on a correct install.
    return FileIsAtLeast(folder.filePath(QString::fromLatin1(model.modelFile)), model.modelFileApproxMegabytes) &&
           folder.exists("voices.bin") && folder.exists("tokens.txt") && folder.exists("espeak-ng-data");
}

QString TranslationService::VoiceModelId() const { return GetSetting(kVoiceModelKey, QString("kokoro")); }
int TranslationService::VoiceId() const {
    return GetSetting(kVoiceKey, hl2::translate::DefaultEnglishVoiceId());
}
double TranslationService::Speed() const { return GetSetting(kSpeedKey, 1.0); }
int TranslationService::VoiceVolumePercent() const { return GetSetting(kVoiceVolumeKey, 100); }
int TranslationService::DuckPercent() const { return GetSetting(kDuckKey, 70); }

void TranslationService::MixSpeechInto(float* samples, std::size_t count) {
    _mixer.MixInto(std::span<float>(samples, count));
}

void TranslationService::ApplyVoiceSettings() {
    _mixer.SetVoiceGain(static_cast<float>(VoiceVolumePercent()) / 100.0f);
    _mixer.SetDuckAmount(static_cast<float>(DuckPercent()) / 100.0f);
    if (auto speaker = _speaker.load()) {
        speaker->SetVoice(VoiceId());
        speaker->SetSpeed(static_cast<float>(Speed()));
    }
}

void TranslationService::StopSpeaker(bool wait) {
    auto old = _speaker.exchange(nullptr);
    if (old) old->Cancel();   // before the Clear: a sentence still being worked on must not arrive after it
    _mixer.Clear();
    if (!old) return;
    if (wait) {
        old.reset();
    } else {
        std::thread([old = std::move(old)]() mutable { old.reset(); }).detach();
    }
}

void TranslationService::ReleaseVoiceNow() {
    if (SpokenTranslationRunning() || !_speaker.load()) return;
    StopSpeaker();
    emit VoiceStatusChanged("The voice is unloaded until it is next needed.", false);
}

void TranslationService::CheckVoiceIdle() {
    // The transmit translation models are large; after five idle minutes they are unloaded, as the note dictation model is.
    constexpr int kTxIdleSecondsBeforeUnload = 5 * 60;
    const auto tx = _tx.load();
    if (!tx || _dictating.load() || tx->Busy()) _txIdleSeconds = 0;
    else if (++_txIdleSeconds >= kTxIdleSecondsBeforeUnload) ReleaseTransmitTranslator();
    // Needed for as long as spoken translation (with captions on) or spot speech is on. Otherwise only a passing announcement loaded it (the welcome,
    // the test voice, "announce frequency"): kept a short while in case another follows, then unloaded.
    constexpr int kIdleSecondsBeforeUnload = 30;
    auto speaker = _speaker.load();
    if (!speaker || SpokenTranslationRunning() || QSettings().value("rx/spotAnnounceEnabled", false).toBool() || !speaker->Idle()) {
        _voiceIdleSeconds = 0;
        return;
    }
    if (++_voiceIdleSeconds < kIdleSecondsBeforeUnload) return;
    _voiceIdleSeconds = 0;
    speaker.reset();
    // Not StopSpeaker: speech already made may still be waiting to play (it goes out with the receive audio), and needs no voice.
    if (auto old = _speaker.exchange(nullptr)) std::thread([old = std::move(old)]() mutable { old.reset(); }).detach();
    emit VoiceStatusChanged("The voice is unloaded until it is next needed.", false);
}

void TranslationService::StartSpeaker() {
    StopSpeaker();
    if (!SpeechAvailable()) {
        emit VoiceStatusChanged("This build of the program does not include the speech engine.", true);
        return;
    }
    const QString modelId = VoiceModelId();
    if (!VoiceModelInstalled(modelId)) {
        emit VoiceStatusChanged("Download the voice first (see the Voice section).", true);
        return;
    }
    const auto& model = hl2::translate::FindTtsModel(modelId.toStdString());
    const std::string folder = VoiceModelFolder(modelId).toStdString();
    const std::string file = model.modelFile;
    const int threads = Threads();

    auto speaker = std::make_shared<hl2::translate::SpeechSpeaker>(
        [folder, file, threads](std::string& error) { return hl2::translate::LoadKokoroSynthesizer(folder, file, threads, error); },
        _mixer,
        [this](bool ok, const std::string& text) { emit VoiceStatusChanged(QString::fromStdString(text), !ok); }, 48000);
    _speaker.store(speaker);
    emit VoiceStatusChanged("Loading the voice...", false);
    ApplyVoiceSettings();
}

void TranslationService::SetSpeakEnabled(bool enabled) {
    _speakEnabled.store(enabled);
    QSettings().setValue(kSpeakKey, enabled);
    if (enabled && _enabled) StartSpeaker();
    else if (enabled) emit VoiceStatusChanged("Spoken translation starts when captions are switched on.", false);
    else {
        StopSpeaker();
        emit VoiceStatusChanged("Spoken translation is off.", false);
    }
    emit SpeakEnabledChanged(enabled);
}

void TranslationService::SetVoiceModelId(const QString& voiceModelId) {
    QSettings().setValue(kVoiceModelKey, voiceModelId);
    if (SpokenTranslationRunning()) StartSpeaker();
    else StopSpeaker();   // the next use loads the newly chosen voice
}

void TranslationService::SetVoiceId(int speakerId) {
    QSettings().setValue(kVoiceKey, speakerId);
    ApplyVoiceSettings();
}

void TranslationService::SetSpeed(double speed) {
    QSettings().setValue(kSpeedKey, speed);
    ApplyVoiceSettings();
}

void TranslationService::SetVoiceVolumePercent(int percent) {
    QSettings().setValue(kVoiceVolumeKey, percent);
    ApplyVoiceSettings();
}

void TranslationService::SetDuckPercent(int percent) {
    QSettings().setValue(kDuckKey, percent);
    ApplyVoiceSettings();
}

void TranslationService::SpeakSample() {
    _voiceIdleSeconds = 0;
    if (!_speaker.load()) StartSpeaker(); // works even when spoken translation itself is switched off
    if (auto speaker = _speaker.load()) speaker->Speak("This is how the translation will sound. CQ, this is a test.");
}

bool TranslationService::Announce(const QString& text) {
    _voiceIdleSeconds = 0;
    if (!SpeechAvailable() || !VoiceModelInstalled(VoiceModelId())) {
        emit VoiceStatusChanged("Download the voice first (View > Audio and Voice > Live Translation > Spoken translation).", true);
        return false;
    }
    if (!_speaker.load()) StartSpeaker();
    if (auto speaker = _speaker.load()) speaker->Speak(text.toStdString());
    return true;
}

bool TranslationService::AnnounceNatural(const QString& text) {
    _voiceIdleSeconds = 0;
    if (!SpeechAvailable() || !VoiceModelInstalled(VoiceModelId())) return false; // quiet: a spot announcement must not nag the status line
    if (!_speaker.load()) StartSpeaker();
    if (auto speaker = _speaker.load()) speaker->Speak(text.toStdString(), hl2::translate::DefaultEnglishVoiceId()); // 3 = Heart, US woman
    return true;
}

void TranslationService::StartVoiceDownload(const QString& voiceModelId) {
    if (_voiceReply || _unpack) return;
    const auto& model = hl2::translate::FindTtsModel(voiceModelId.toStdString());
    const QString ttsFolder = ModelsFolder() + "/tts";
    QDir().mkpath(ttsFolder);
    const QString archive = ttsFolder + "/" + QString::fromLatin1(model.archiveFile);

    _voicePartFile = std::make_unique<QFile>(archive + ".part");
    if (!_voicePartFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        emit VoiceDownloadFinished(false, "Could not create the file " + archive + ".part");
        _voicePartFile.reset();
        return;
    }
    QNetworkRequest request{QUrl(QString::fromLatin1(model.url))};
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    _voiceChecksum.Reset();
    _voiceReply = _network->get(request);

    connect(_voiceReply, &QNetworkReply::readyRead, this, [this] {
        if (!_voiceReply || !_voicePartFile) return;
        const QByteArray chunk = _voiceReply->readAll();
        _voiceChecksum.Add(chunk);
        _voicePartFile->write(chunk);
    });
    connect(_voiceReply, &QNetworkReply::downloadProgress, this,
            [this](qint64 received, qint64 total) { emit VoiceDownloadProgress(received, total); });
    connect(_voiceReply, &QNetworkReply::finished, this, [this, archive, voiceModelId, ttsFolder, megabytes = model.approxMegabytes, expectedSha = model.sha256] {
        QNetworkReply* reply = _voiceReply;
        if (!reply) return;
        const bool ok = reply->error() == QNetworkReply::NoError;
        const QString errorText = reply->errorString();
        if (_voicePartFile) {
            if (ok) {
                const QByteArray tail = reply->readAll();
                _voiceChecksum.Add(tail);
                _voicePartFile->write(tail);
            }
            _voicePartFile->close();
        }
        const bool checksumOk = !ok || DownloadChecksum::Matches(_voiceChecksum.Hex(), expectedSha);
        const qint64 size = _voicePartFile ? QFileInfo(_voicePartFile->fileName()).size() : 0;
        const bool bigEnough = size >= static_cast<qint64>(megabytes) * 1024 * 1024 * 3 / 10; // archives are compressed
        reply->deleteLater();
        _voiceReply = nullptr;
        if (!(ok && bigEnough && checksumOk)) {
            if (_voicePartFile) QFile::remove(_voicePartFile->fileName());
            _voicePartFile.reset();
            emit VoiceDownloadFinished(false, !ok ? "Download failed: " + errorText
                                              : !checksumOk ? QString(kChecksumFailedText)
                                                            : QString("The download was incomplete."));
            return;
        }
        QFile::remove(archive);
        _voicePartFile->rename(archive);
        _voicePartFile.reset();

        // Unpack with the tar program that ships with Windows 10 and later (it reads .tar.bz2).
        emit VoiceDownloadProgress(0, 0);
        emit VoiceStatusChanged("Unpacking the voice...", false);
        _unpack = new QProcess(this);
        _unpack->setProgram(TarProgram());
        _unpack->setArguments({"-xjf", archive, "-C", ttsFolder});
        connect(_unpack, &QProcess::finished, this, [this, archive, voiceModelId](int exitCode, QProcess::ExitStatus) {
            const bool installed = exitCode == 0 && VoiceModelInstalled(voiceModelId);
            QFile::remove(archive);
            if (_unpack) _unpack->deleteLater();
            _unpack = nullptr;
            emit VoiceDownloadFinished(installed, installed ? "Voice downloaded." : "The voice could not be unpacked.");
            if (installed && SpokenTranslationRunning()) StartSpeaker();
        });
        connect(_unpack, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
            if (_unpack && _unpack->state() == QProcess::NotRunning) {
                _unpack->deleteLater();
                _unpack = nullptr;
                emit VoiceDownloadFinished(false, "The unpacking program (tar) could not be started.");
            }
        });
        _unpack->start();
    });
}

void TranslationService::CancelVoiceDownload() {
    if (_voiceReply) _voiceReply->abort();
}

// ==== Transmit translation ==================================================================================================

bool TranslationService::TransmitTranslationAvailable() const {
    return hl2::translate::WhisperAvailable() && hl2::translate::TextTranslationAvailable() &&
           hl2::translate::SpeechSynthesisAvailable();
}

QString TranslationService::TxModelFolder() const { return ModelsFolder() + "/translation"; }

bool TranslationService::TxModelInstalled(const QString& txModelId) const {
    const auto& model = hl2::translate::FindTranslationModel(txModelId.toStdString());
    return FileIsAtLeast(TxModelFolder() + "/" + QString::fromLatin1(model.fileName), model.approxMegabytes);
}

QString TranslationService::TxModelId() const {
    QSettings settings;
    if (settings.contains(kTxModelKey)) return settings.value(kTxModelKey).toString();
    // The 12B model is clearly better and fits on a 12 GB graphics card; use it when it has been downloaded.
    return TxModelInstalled("translategemma-12b") ? "translategemma-12b" : "translategemma-4b";
}

QString TranslationService::TxLanguage() const { return GetSetting(kTxLanguageKey, QString("fr")); }

int TranslationService::TxVoiceId() const {
    const QString language = TxLanguage();
    const auto voices = hl2::translate::VoicesForLanguage(language.toStdString());
    const int fallback = voices.empty() ? 0 : voices[0].speakerId;
    return GetSetting(QString("translation/txVoice/%1").arg(language), fallback);
}

bool TranslationService::TxConfirm() const { return GetSetting(kTxConfirmKey, true); }

void TranslationService::PushMicAudio(const float* samples, std::size_t count) {
    if (!_dictating.load(std::memory_order_relaxed) && !_noteDictating.load(std::memory_order_relaxed)) return;
    std::lock_guard lock(_micMutex);
    constexpr std::size_t kMaxSamples = 48000 * 30;
    if (_micBuffer.size() >= kMaxSamples) return; // a stuck button cannot grow this without limit
    _micBuffer.insert(_micBuffer.end(), samples, samples + std::min(count, kMaxSamples - _micBuffer.size()));
}

void TranslationService::ApplyTxTarget() {
    if (auto tx = _tx.load()) tx->SetTarget(TxLanguage().toStdString(), TxVoiceId(), static_cast<float>(Speed()));
}

std::shared_ptr<hl2::translate::ITextTranslator> TranslationService::SharedTranslator(const std::string& path, int threads,
                                                                                std::string& error) {
    std::lock_guard lock(_sharedTranslatorMutex);
    if (auto existing = _sharedTranslator.lock(); existing && _sharedTranslatorPath == path) return existing;
    auto loaded = hl2::translate::LoadLlamaTranslator(path, threads, error);
    // Remember recent translations: stock phrases and a station repeating itself come back instantly and do not queue behind the model.
    loaded = hl2::translate::MakeCachingTranslator(std::move(loaded));
    _sharedTranslator = loaded;
    _sharedTranslatorPath = path;
    return loaded;
}

void TranslationService::EnsureTransmitTranslator() {
    if (_tx.load()) return;
    const QString recognizerPath = ModelFilePath(ModelId());
    const QString translatorPath = TxModelFolder() + "/" + QString::fromLatin1(hl2::translate::FindTranslationModel(TxModelId().toStdString()).fileName);
    const QString voiceFolder = VoiceModelFolder(VoiceModelId());
    const std::string voiceFile = hl2::translate::FindTtsModel(VoiceModelId().toStdString()).modelFile;
    const int threads = Threads();

    hl2::translate::TransmitTranslator::Callbacks callbacks;
    callbacks.onStatus = [this](const std::string& text, bool failed) {
        emit TxStatusChanged(QString::fromStdString(text), failed);
    };
    callbacks.onTranslated = [this](const std::string& heard, const std::string& translated) {
        const bool confirm = TxConfirm();
        emit TxTranslated(QString::fromStdString(heard), QString::fromStdString(translated), confirm);
        if (!confirm) {
            QMetaObject::invokeMethod(this, [this, translated] { ApproveTransmit(QString::fromStdString(translated)); },
                                      Qt::QueuedConnection);
        }
    };
    callbacks.onSpeech = [this](std::vector<float> speech) {
        {
            std::lock_guard lock(_lastSpeechMutex);
            _lastSpeech = speech;
        }
        emit TransmitRequested(QVector<float>(speech.begin(), speech.end()));
    };

    auto tx = std::make_shared<hl2::translate::TransmitTranslator>(
        [recognizerPath, threads, recognizerModelId = ModelId()](std::string& error) {
            return hl2::translate::LoadSpeechRecognizer(hl2::translate::FindWhisperModel(recognizerModelId.toStdString()),
                                                        recognizerPath.toStdString(), threads, error);
        },
        [this, translatorPath, threads](std::string& error) {
            return SharedTranslator(translatorPath.toStdString(), threads, error);
        },
        [voiceFolder, voiceFile, threads](const std::string& language, std::string& error) {
            return hl2::translate::LoadKokoroSynthesizer(voiceFolder.toStdString(), voiceFile, threads, error, language);
        },
        callbacks);
    _tx.store(tx);
    ApplyTxTarget();
}

void TranslationService::SetTxLanguage(const QString& languageCode) {
    QSettings().setValue(kTxLanguageKey, languageCode);
    ApplyTxTarget();
}

void TranslationService::SetTxVoiceId(int speakerId) {
    QSettings().setValue(QString("translation/txVoice/%1").arg(TxLanguage()), speakerId);
    ApplyTxTarget();
}

void TranslationService::SetTxModelId(const QString& txModelId) {
    QSettings().setValue(kTxModelKey, txModelId);
    // A different model needs a fresh pipeline; it is rebuilt on the next dictation.
    auto old = _tx.exchange(nullptr);
    if (old) std::thread([old = std::move(old)]() mutable { old.reset(); }).detach();
    if (_enabled && TranslateToEnglish()) ScheduleRestart(); // receive translation uses the same model
}

void TranslationService::ReleaseTransmitTranslator() {
    const auto current = _tx.load();
    if (!current || _dictating.load() || current->Busy()) return;
    _txIdleSeconds = 0;
    auto old = _tx.exchange(nullptr);
    if (!old) return;
    Log("transmit: translation models unloaded until next needed");
    std::thread([old = std::move(old)]() mutable { old.reset(); }).detach();
}

void TranslationService::SetTxConfirm(bool confirm) { QSettings().setValue(kTxConfirmKey, confirm); }

void TranslationService::RememberCaption(const QString& text, const QString& original) {
    std::lock_guard lock(_recentMutex);
    _recentCaptions << text;
    while (_recentCaptions.size() > 20) _recentCaptions.removeFirst();
    for (const QString& source : {text, original}) {
        if (source.isEmpty()) continue;
        for (const auto& call : hl2::logbook::FindCallsigns(source.toStdString())) {
            QString line = QString::fromStdString(call);
            if (const auto country = hl2::logbook::LookupCountry(call, std::nullopt)) line += ", " + QString::fromStdString(*country);
            _recentStations.removeAll(line);
            _recentStations << line;
            while (_recentStations.size() > 15) _recentStations.removeFirst();
        }
    }
}

QStringList TranslationService::RecentCaptionLines(int count) const {
    std::lock_guard lock(_recentMutex);
    return _recentCaptions.mid(std::max(0, static_cast<int>(_recentCaptions.size()) - count));
}

QStringList TranslationService::RecentStationLines(int count) const {
    std::lock_guard lock(_recentMutex);
    return _recentStations.mid(std::max(0, static_cast<int>(_recentStations.size()) - count));
}

bool TranslationService::BeginNoteDictation() { return BeginMicCapture(0); }
bool TranslationService::BeginVoiceCommand() { return BeginMicCapture(1); }
void TranslationService::EndNoteDictation() { if (_capturePurpose.load() == 0) EndMicCapture(); }
void TranslationService::EndVoiceCommand() { if (_capturePurpose.load() == 1) EndMicCapture(); }

bool TranslationService::BeginMicCapture(int purpose) {
    const bool command = purpose == 1;
    auto fail = [&](const QString& text) {
        if (command) emit VoiceCommandStatus(text, true);
        else emit NoteStatusChanged(text, true);
        return false;
    };
    if (_noteDictating.load()) return false;   // already listening (a repeated key press)
    if (_dictating.load()) return fail("Transmit translation is listening; finish that first.");
    if (!RecognizerAvailable() || !ModelInstalled(ModelId())) {
        return fail("Download a speech model first (View, Live Translation, Speech model).");
    }
    if (!_noteDictator) {
        const QString path = ModelFilePath(ModelId());
        const int threads = Threads();
        _noteDictator = std::make_shared<hl2::translate::NoteDictator>(
            [path, threads, noteModelId = ModelId()](std::string& error) {
                return hl2::translate::LoadSpeechRecognizer(hl2::translate::FindWhisperModel(noteModelId.toStdString()), path.toStdString(),
                                                            threads, error);
            },
            [this](const hl2::translate::NoteDictator::Result& result) {
                const QString message = QString::fromStdString(result.message);
                if (result.purpose == hl2::translate::NoteDictator::Purpose::Command) {
                    if (result.ok) emit VoiceCommandHeard(QString::fromStdString(result.text));
                    else emit VoiceCommandStatus(message, true);
                } else {
                    if (result.ok) emit NoteDictated(QString::fromStdString(result.text));
                    emit NoteStatusChanged(message, !result.ok);
                }
            });
    }
    {
        std::lock_guard lock(_micMutex);
        _micBuffer.clear();
    }
    _capturePurpose.store(purpose);
    _noteDictating.store(true);
    if (command) {
        emit VoiceCommandListening(true);
    } else {
        emit NoteDictationChanged(true);
        emit NoteStatusChanged("Listening - speak your note, and let go of the button when you have finished.", false);
    }
    return true;
}

void TranslationService::EndMicCapture() {
    if (!_noteDictating.exchange(false)) return;
    const bool command = _capturePurpose.load() == 1;
    if (command) emit VoiceCommandListening(false);
    else emit NoteDictationChanged(false);
    std::vector<float> audio;
    {
        std::lock_guard lock(_micMutex);
        audio.swap(_micBuffer);
    }
    if (!command) emit NoteStatusChanged("Writing it down...", false);
    if (_noteDictator) {
        _noteDictator->Transcribe(std::move(audio), "en",
                                  command ? hl2::translate::NoteDictator::Purpose::Command : hl2::translate::NoteDictator::Purpose::Note);
    }
    // Free the speech model after five idle minutes (it is only needed while notes are being dictated).
    if (!_noteIdleTimer) {
        _noteIdleTimer = new QTimer(this);
        _noteIdleTimer->setSingleShot(true);
        connect(_noteIdleTimer, &QTimer::timeout, this, [this] {
            if (_noteDictator && !_noteDictator->Busy() && !_noteDictating.load()) {
                auto old = std::move(_noteDictator);
                std::thread([old = std::move(old)]() mutable { old.reset(); }).detach();
            }
        });
    }
    _noteIdleTimer->start(5 * 60 * 1000);
}

void TranslationService::CancelVoiceCommand() { if (_capturePurpose.load() == 1) CancelNoteDictation(); }

void TranslationService::CancelNoteDictation() {
    if (!_noteDictating.exchange(false)) return;
    if (_noteIdleTimer) _noteIdleTimer->start(5 * 60 * 1000);   // so a speech model loaded earlier is still unloaded
    if (_capturePurpose.load() == 1) emit VoiceCommandListening(false);
    else emit NoteDictationChanged(false);
    std::lock_guard lock(_micMutex);
    _micBuffer.clear();
}

void TranslationService::BeginDictation() {
    if (!TransmitTranslationAvailable()) {
        emit TxStatusChanged("This build of the program does not include transmit translation.", true);
        return;
    }
    if (!ModelInstalled(ModelId())) {
        emit TxStatusChanged("Download the speech model first (Speech model section).", true);
        return;
    }
    if (!TxModelInstalled(TxModelId())) {
        emit TxStatusChanged("Download the translation model first (Transmit translation section).", true);
        return;
    }
    if (!VoiceModelInstalled(VoiceModelId())) {
        emit TxStatusChanged("Download the voice first (Spoken translation section).", true);
        return;
    }
    EnsureTransmitTranslator(); // starts loading the models in the background while the operator speaks
    {
        std::lock_guard lock(_micMutex);
        _micBuffer.clear();
    }
    _txIdleSeconds = 0;
    _dictating.store(true);
    emit TxDictationChanged(true);
    emit TxStatusChanged("Listening - speak in English, and let go of the button when you have finished.", false);
}

void TranslationService::EndDictation() {
    if (!_dictating.exchange(false)) return;
    emit TxDictationChanged(false);
    std::vector<float> audio;
    {
        std::lock_guard lock(_micMutex);
        audio.swap(_micBuffer);
    }
    _txIdleSeconds = 0;
    if (auto tx = _tx.load()) {
        ApplyTxTarget();
        tx->Translate(std::move(audio));
    }
}

void TranslationService::CancelDictation() {
    if (!_dictating.exchange(false)) return;
    emit TxDictationChanged(false);
    std::lock_guard lock(_micMutex);
    _micBuffer.clear();
}

void TranslationService::ApproveTransmit(const QString& text) {
    // The models may have been unloaded while the operator was reading the translation.
    if (!_tx.load() && TransmitTranslationAvailable() && VoiceModelInstalled(VoiceModelId())) EnsureTransmitTranslator();
    _txIdleSeconds = 0;
    if (auto tx = _tx.load()) {
        ApplyTxTarget();
        emit TxStatusChanged("Preparing the voice...", false);
        tx->Speak(text.toStdString());
    }
}

bool TranslationService::HasLastTransmit() const {
    std::lock_guard lock(_lastSpeechMutex);
    return !_lastSpeech.empty();
}

void TranslationService::RepeatLastTransmit() {
    std::vector<float> speech;
    {
        std::lock_guard lock(_lastSpeechMutex);
        speech = _lastSpeech;
    }
    if (speech.empty()) {
        emit TxStatusChanged("Nothing to repeat yet - transmit a translated message first.", true);
        return;
    }
    emit TxStatusChanged("Repeating the last message...", false);
    emit TransmitRequested(QVector<float>(speech.begin(), speech.end()));
}

void TranslationService::DiscardTransmit() {
    if (auto tx = _tx.load()) tx->CancelPending();
    emit TxStatusChanged("Discarded - nothing was sent.", false);
}

void TranslationService::StopTransmit() {
    if (auto tx = _tx.load()) tx->CancelPending();
    emit TransmitStopRequested();
}

void TranslationService::NotifyTransmitFinished(bool ok, const QString& message) {
    emit TxStatusChanged(message, !ok);
    emit TxTransmitState(ok ? "Idle" : message);
}

void TranslationService::StartTxModelDownload(const QString& txModelId) {
    if (_txModelReply) return;
    const auto& model = hl2::translate::FindTranslationModel(txModelId.toStdString());
    QDir().mkpath(TxModelFolder());
    const QString finalPath = TxModelFolder() + "/" + QString::fromLatin1(model.fileName);
    _txModelPartFile = std::make_unique<QFile>(finalPath + ".part");
    if (!_txModelPartFile->open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        emit TxModelDownloadFinished(false, "Could not create the file " + finalPath + ".part");
        _txModelPartFile.reset();
        return;
    }
    QNetworkRequest request{QUrl(QString::fromLatin1(model.url))};
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    _txModelChecksum.Reset();
    _txModelReply = _network->get(request);
    connect(_txModelReply, &QNetworkReply::readyRead, this, [this] {
        if (!_txModelReply || !_txModelPartFile) return;
        const QByteArray chunk = _txModelReply->readAll();
        _txModelChecksum.Add(chunk);
        _txModelPartFile->write(chunk);
    });
    connect(_txModelReply, &QNetworkReply::downloadProgress, this,
            [this](qint64 received, qint64 total) { emit TxModelDownloadProgress(received, total); });
    connect(_txModelReply, &QNetworkReply::finished, this, [this, finalPath, megabytes = model.approxMegabytes, expectedSha = model.sha256] {
        QNetworkReply* reply = _txModelReply;
        if (!reply) return;
        const bool ok = reply->error() == QNetworkReply::NoError;
        const QString errorText = reply->errorString();
        if (_txModelPartFile) {
            if (ok) {
                const QByteArray tail = reply->readAll();
                _txModelChecksum.Add(tail);
                _txModelPartFile->write(tail);
            }
            _txModelPartFile->close();
        }
        const bool checksumOk = !ok || DownloadChecksum::Matches(_txModelChecksum.Hex(), expectedSha);
        const qint64 size = _txModelPartFile ? QFileInfo(_txModelPartFile->fileName()).size() : 0;
        const bool bigEnough = size >= static_cast<qint64>(megabytes) * 1024 * 1024 * 9 / 10;
        if (ok && bigEnough && checksumOk) {
            QFile::remove(finalPath);
            const bool renamed = _txModelPartFile->rename(finalPath);
            emit TxModelDownloadFinished(renamed, renamed ? "Translation model downloaded." : "Could not save the model file.");
            if (renamed && _enabled && TranslateToEnglish()) QMetaObject::invokeMethod(this, [this] { Restart(); }, Qt::QueuedConnection);
        } else {
            if (_txModelPartFile) QFile::remove(_txModelPartFile->fileName());
            emit TxModelDownloadFinished(false, !ok ? "Download failed: " + errorText
                                                : !checksumOk ? QString(kChecksumFailedText)
                                                              : QString("The download was incomplete."));
        }
        _txModelPartFile.reset();
        reply->deleteLater();
        _txModelReply = nullptr;
    });
}

void TranslationService::CancelTxModelDownload() {
    if (_txModelReply) _txModelReply->abort();
}

} // namespace hl2::gui
