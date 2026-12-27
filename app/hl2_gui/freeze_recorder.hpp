#pragma once

// Linux only. If the window stops responding for 5 seconds, writes where
// every thread is to ~/t1-freeze.txt, so a hang can be looked into without a
// debugger (which needs the password to attach). Added 2026-12-27 after one
// unexplained hang on Disconnect.
//
// A timer on the main thread marks the time; a second thread notices when the
// marks stop and signals each thread to print its own stack. Watching starts
// with the first mark, so slow start-up work does not count. Keep the object
// alive past the main window so a hang while closing is caught too.

#include <QDir>
#include <QObject>
#include <QTimer>

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <dirent.h>
#include <execinfo.h>
#include <fcntl.h>
#include <string>
#include <sys/syscall.h>
#include <thread>
#include <unistd.h>

class FreezeRecorder {
public:
    FreezeRecorder() {
        _path = (QDir::homePath() + "/t1-freeze.txt").toStdString();
        void* warm[1];
        backtrace(warm, 1);   // loads the unwinder now, not inside the signal handler
        struct sigaction action {};
        action.sa_handler = &PrintOwnStack;
        action.sa_flags = SA_RESTART;
        sigaction(SIGUSR2, &action, nullptr);

        QObject::connect(&_timer, &QTimer::timeout, [this] { _lastMarkMs.store(NowMs()); });
        _timer.start(500);
        _watcher = std::thread([this] { Watch(); });
    }

    ~FreezeRecorder() {
        _stop.store(true);
        _watcher.join();
    }

private:
    static constexpr long long kFrozenMs = 5000;
    static inline std::atomic<int> s_fd{-1};

    static long long NowMs() {
        return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    static void PrintOwnStack(int) {
        const int fd = s_fd.load();
        if (fd < 0) return;
        void* frames[48];
        backtrace_symbols_fd(frames, backtrace(frames, 48), fd);
    }

    void Watch() {
        bool recorded = false;
        while (!_stop.load()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            const long long mark = _lastMarkMs.load();
            if (mark == 0) continue;
            const bool frozen = NowMs() - mark > kFrozenMs;
            if (frozen && !recorded) Record();
            if (!frozen && recorded) Note("The window is responding again.");
            recorded = frozen;
        }
    }

    void Note(const char* text) {
        if (FILE* file = std::fopen(_path.c_str(), "a")) {
            const std::time_t now = std::time(nullptr);
            std::fprintf(file, "%s  %s", text, std::ctime(&now));
            std::fclose(file);
        }
    }

    void Record() {
        Note("The window stopped responding.");
        const int fd = ::open(_path.c_str(), O_WRONLY | O_APPEND);
        DIR* tasks = opendir("/proc/self/task");
        if (fd < 0 || !tasks) {
            if (fd >= 0) ::close(fd);
            if (tasks) closedir(tasks);
            return;
        }
        s_fd.store(fd);
        const long self = syscall(SYS_gettid);
        while (const dirent* entry = readdir(tasks)) {
            const long tid = std::atol(entry->d_name);
            if (tid <= 0 || tid == self) continue;
            char name[32] = "";
            if (FILE* comm = std::fopen(("/proc/self/task/" + std::string(entry->d_name) + "/comm").c_str(), "r")) {
                if (!std::fgets(name, sizeof name, comm)) name[0] = 0;
                std::fclose(comm);
            }
            dprintf(fd, "\n== thread %ld%s %s", tid, tid == getpid() ? " (main)" : "", name);
            syscall(SYS_tgkill, getpid(), tid, SIGUSR2);
            std::this_thread::sleep_for(std::chrono::milliseconds(20));   // one at a time, so stacks do not interleave
        }
        closedir(tasks);
        s_fd.store(-1);
        ::close(fd);
    }

    QTimer _timer;
    std::thread _watcher;
    std::string _path;
    std::atomic<long long> _lastMarkMs{0};
    std::atomic<bool> _stop{false};
};
