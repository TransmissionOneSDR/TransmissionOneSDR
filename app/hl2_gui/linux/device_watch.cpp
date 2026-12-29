#include "linux/device_watch.hpp"

#include <QElapsedTimer>
#include <QHash>
#include <QMessageBox>
#include <QSettings>
#include <QWidget>

#include <pulse/pulseaudio.h>

#include <optional>

namespace hl2::gui {
namespace {

struct Seen {
    QHash<QString, QString> names;   // device id -> the name people know it by
    int listsDone = 0;
};

template <typename Info>
void Note(pa_context*, const Info* info, int end, void* data) {
    auto* seen = static_cast<Seen*>(data);
    if (end != 0) ++seen->listsDone;
    else seen->names.insert(QString::fromUtf8(info->name), QString::fromUtf8(info->description));
}

// Everything the sound server has, or nothing when it cannot be asked (then nobody is warned). Never waits long.
std::optional<QHash<QString, QString>> ServerDevices() {
    pa_mainloop* loop = pa_mainloop_new();
    pa_context* context = pa_context_new(pa_mainloop_get_api(loop), "Transmission One SDR device check");
    Seen seen;
    bool asked = false;
    pa_operation* sinks = nullptr;
    pa_operation* sources = nullptr;
    QElapsedTimer waited;
    waited.start();
    if (pa_context_connect(context, nullptr, PA_CONTEXT_NOAUTOSPAWN, nullptr) >= 0) {
        while (seen.listsDone < 2 && waited.elapsed() < 500) {
            if (pa_mainloop_prepare(loop, 50000) < 0 || pa_mainloop_poll(loop) < 0 || pa_mainloop_dispatch(loop) < 0) break;
            const pa_context_state_t state = pa_context_get_state(context);
            if (!PA_CONTEXT_IS_GOOD(state)) break;
            if (state == PA_CONTEXT_READY && !asked) {
                sinks = pa_context_get_sink_info_list(context, &Note<pa_sink_info>, &seen);
                sources = pa_context_get_source_info_list(context, &Note<pa_source_info>, &seen);
                asked = true;
            }
        }
    }
    if (sinks) pa_operation_unref(sinks);
    if (sources) pa_operation_unref(sources);
    pa_context_disconnect(context);
    pa_context_unref(context);
    pa_mainloop_free(loop);
    if (seen.listsDone < 2) return std::nullopt;
    return seen.names;
}

} // namespace

DeviceWatch::DeviceWatch(QWidget* window) : QObject(window), _window(window) {
    connect(&_timer, &QTimer::timeout, this, [this] { Check(); });
    _timer.start(4000);
}

void DeviceWatch::Check() {
    const auto devices = ServerDevices();
    if (!devices) return;
    QSettings settings;
    QStringList keys{"audio/outputDeviceId", "audio/inputDeviceId", "audio/rx2OutputDeviceId"};
    for (const char* cable : {"vac", "vac2"})
        if (settings.value(QString("%1/enabled").arg(cable)).toBool())
            keys << QString("%1/outputDeviceId").arg(cable) << QString("%1/inputDeviceId").arg(cable);
    QStringList saved;
    for (const QString& key : keys) {
        const QString id = settings.value(key).toString();
        saved << id;
        if (devices->contains(id)) settings.setValue("audio/deviceNames/" + id, devices->value(id));   // to name it when it is gone
    }
    const QStringList missing = MissingDevices(saved, QSet<QString>(devices->keyBegin(), devices->keyEnd()));
    QStringList news;
    bool microphone = false;
    for (const QString& id : missing) {
        if (_told.contains(id)) continue;
        news << settings.value("audio/deviceNames/" + id, id).toString();
        microphone = microphone || id == settings.value("audio/inputDeviceId").toString();
    }
    _told = QSet<QString>(missing.begin(), missing.end());   // one that comes back is reported again if it goes again
    if (news.isEmpty()) return;
    QString text = "This sound device is not there:\n\n" + news.join('\n') +
                   "\n\nSound may be going to the system's default device instead. Plug it in again, then Disconnect and Connect.";
    if (microphone) text += "\n\nIt is your transmit microphone: check which microphone is in use before you transmit.";
    auto* box = new QMessageBox(QMessageBox::Warning, "Sound device missing", text, QMessageBox::Ok, _window);
    box->setAttribute(Qt::WA_DeleteOnClose);
    box->setModal(false);
    box->show();
}

} // namespace hl2::gui
