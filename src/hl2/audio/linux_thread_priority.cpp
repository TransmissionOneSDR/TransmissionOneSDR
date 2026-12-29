#include "hl2/audio/thread_priority.hpp"

#include <QDBusConnection>
#include <QDBusMessage>

#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

extern "C" int t1_raise_thread_priority(int nice) {
    const auto thread = static_cast<id_t>(syscall(SYS_gettid));
    if (setpriority(PRIO_PROCESS, thread, nice) == 0) return 1;
    // High priority only, never real time: a thread that ran away could not take the computer with it.
    QDBusMessage ask = QDBusMessage::createMethodCall("org.freedesktop.RealtimeKit1", "/org/freedesktop/RealtimeKit1",
                                                      "org.freedesktop.RealtimeKit1", "MakeThreadHighPriority");
    ask << static_cast<qulonglong>(thread) << static_cast<qint32>(nice);
    return QDBusConnection::systemBus().call(ask, QDBus::Block, 500).type() == QDBusMessage::ReplyMessage ? 1 : 0;
}
