#include "hl2/helper/client.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <fcntl.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>
#include <filesystem>
#endif

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>

#include "protocol.hpp"   // sdrplay_helper/

namespace hl2::helper {

namespace protocol = t1sdrplay::protocol;

namespace {
constexpr auto kReplyTime = std::chrono::seconds(20);
constexpr auto kStopTime = std::chrono::seconds(5);   // the window waits while this runs

#ifdef _WIN32
void CloseIf(HANDLE& handle) {
    if (handle && handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
    handle = nullptr;
}

bool ReadAll(HANDLE handle, void* data, std::size_t size) {
    char* p = static_cast<char*>(data);
    while (size > 0) {
        DWORD read = 0;
        if (!ReadFile(handle, p, static_cast<DWORD>(size), &read, nullptr) || read == 0) return false;
        p += read;
        size -= read;
    }
    return true;
}
#else
void CloseIf(int& fd) {
    if (fd >= 0) ::close(fd);
    fd = -1;
}

bool ReadAll(int fd, void* data, std::size_t size) {
    char* p = static_cast<char*>(data);
    while (size > 0) {
        const ssize_t got = ::read(fd, p, size);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) return false;
        p += got;
        size -= static_cast<std::size_t>(got);
    }
    return true;
}

/// The options' one command line (quotes around anything with spaces) as separate arguments.
std::vector<std::string> Split(const std::wstring& line) {
    std::vector<std::string> parts;
    std::wstring part;
    bool quoted = false, any = false;
    const auto finish = [&] {
        if (any) parts.push_back(std::filesystem::path(part).string());
        part.clear();
        any = false;
    };
    for (const wchar_t c : line) {
        if (c == L'"') { quoted = !quoted; any = true; }
        else if (c == L' ' && !quoted) finish();
        else { part += c; any = true; }
    }
    finish();
    return parts;
}
#endif
} // namespace

#ifdef _WIN32
std::wstring PathBesideProgram(const wchar_t* folder, const wchar_t* exe) {
    std::wstring path(32768, L'\0');
    path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
    return path.substr(0, path.find_last_of(L"\\/") + 1) + folder + L"\\" + exe;
}
#else
std::wstring PathBesideProgram(const wchar_t* folder, const wchar_t* exe) {
    std::error_code ec;
    const auto program = std::filesystem::read_symlink("/proc/self/exe", ec);
    return (program.parent_path() / folder / std::filesystem::path(exe).stem()).wstring();   // no ".exe" here
}
#endif

struct Client::Impl {
    Options options;

#ifdef _WIN32
    HANDLE process = nullptr;
    HANDLE toHelper = nullptr;
    HANDLE fromHelper = nullptr;
#else
    pid_t process = 0;
    int toHelper = -1;
    int fromHelper = -1;
#endif
    std::thread reader;
    std::mutex writing;

    std::mutex mutex;                 // the three below
    std::condition_variable replied;
    std::optional<std::pair<protocol::Type, std::string>> reply;
    bool gone = false;

    std::mutex delivering;            // held while a block is handed on, so Stop can promise there are no more
    Block block;
    std::function<void(bool)> onOverload;
    std::function<void(const std::vector<char>&)> onWide;

#ifdef _WIN32
    bool Launch() {
        SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
        HANDLE childIn = nullptr, childOut = nullptr;
        bool ok = CreatePipe(&childIn, &toHelper, &inherit, 1 << 16) && CreatePipe(&fromHelper, &childOut, &inherit, 1 << 20);
        if (ok) ok = SetHandleInformation(toHelper, HANDLE_FLAG_INHERIT, 0) && SetHandleInformation(fromHelper, HANDLE_FLAG_INHERIT, 0);
        HANDLE nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, nullptr);

        // Only these three handles go to the helper.
        HANDLE handles[3] = {childIn, childOut, nul};
        SIZE_T size = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
        std::vector<unsigned char> storage(size);
        auto* attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        const bool listMade = ok && InitializeProcThreadAttributeList(attributes, 1, 0, &size);
        ok = listMade && UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles, sizeof handles, nullptr, nullptr);
        if (ok) {
            STARTUPINFOEXW startup{};
            startup.StartupInfo.cb = sizeof startup;
            startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
            startup.StartupInfo.hStdInput = childIn;
            startup.StartupInfo.hStdOutput = childOut;
            startup.StartupInfo.hStdError = nul;
            startup.lpAttributeList = attributes;
            std::wstring command = L"\"" + options.helperPath + L"\"" + options.arguments;
            PROCESS_INFORMATION info{};
            ok = CreateProcessW(options.helperPath.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT,
                                nullptr, nullptr, &startup.StartupInfo, &info);
            if (ok) {
                process = info.hProcess;
                CloseHandle(info.hThread);
            }
        }
        if (listMade) DeleteProcThreadAttributeList(attributes);
        CloseIf(childIn);
        CloseIf(childOut);
        CloseIf(nul);
        if (ok) reader = std::thread([this] { Read(); });
        return ok;
    }
#else
    bool Launch() {
        // A socket to the helper's input, so that writing to a helper which has gone is an error and not a signal that ends the program.
        int in[2] = {-1, -1}, out[2] = {-1, -1};
        bool ok = ::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, in) == 0 && ::pipe2(out, O_CLOEXEC) == 0;
        if (ok) {
            posix_spawn_file_actions_t actions;
            posix_spawn_file_actions_init(&actions);
            posix_spawn_file_actions_adddup2(&actions, in[0], 0);
            posix_spawn_file_actions_adddup2(&actions, out[1], 1);
            posix_spawn_file_actions_addopen(&actions, 2, "/dev/null", O_WRONLY, 0);
            posix_spawn_file_actions_addclosefrom_np(&actions, 3);   // only these three go to the helper
            const std::string path = std::filesystem::path(options.helperPath).string();
            std::vector<std::string> words = Split(options.arguments);
            words.insert(words.begin(), path);
            std::vector<char*> argv;
            for (std::string& word : words) argv.push_back(word.data());
            argv.push_back(nullptr);
            pid_t child = 0;
            ok = ::posix_spawn(&child, path.c_str(), &actions, nullptr, argv.data(), environ) == 0;
            if (ok) process = child;
            posix_spawn_file_actions_destroy(&actions);
        }
        CloseIf(in[0]);
        CloseIf(out[1]);
        if (ok) {
            toHelper = in[1];
            fromHelper = out[0];
            reader = std::thread([this] { Read(); });
        } else {
            CloseIf(in[1]);
            CloseIf(out[0]);
        }
        return ok;
    }
#endif

    void Read() {
        std::vector<char> payload;
        for (;;) {
            protocol::Header header;
            if (!ReadAll(fromHelper, &header, sizeof header) || header.length > protocol::kLargestPayload) break;
            payload.resize(header.length);
            if (header.length && !ReadAll(fromHelper, payload.data(), payload.size())) break;
            const auto type = static_cast<protocol::Type>(header.type);
            if (type == protocol::Type::Samples || type == protocol::Type::FloatSamples) {
                std::lock_guard lock(delivering);
                if (block && !payload.empty()) block(type == protocol::Type::FloatSamples, payload);
            } else if (type == protocol::Type::Wide) {
                std::lock_guard lock(delivering);
                if (block && onWide) onWide(payload);
            } else if (type == protocol::Type::Overload) {
                if (onOverload && !payload.empty()) onOverload(payload[0] != 0);
            } else {
                std::lock_guard lock(mutex);
                reply.emplace(type, std::string(payload.begin(), payload.end()));
                replied.notify_all();
            }
        }
        std::lock_guard lock(mutex);
        gone = true;
        replied.notify_all();
    }

    void Send(const std::string& command) {
        std::lock_guard lock(writing);
        const std::string line = command + "\n";
#ifdef _WIN32
        if (!toHelper) return;
        DWORD written = 0;
        WriteFile(toHelper, line.data(), static_cast<DWORD>(line.size()), &written, nullptr);
#else
        if (toHelper < 0) return;
        (void)::send(toHelper, line.data(), line.size(), MSG_NOSIGNAL);
#endif
    }

    /// Sends `command` (empty: just waits) and waits for the answer `wanted`.
    bool Ask(const std::string& command, protocol::Type wanted, std::string* error, std::chrono::seconds time = kReplyTime) {
        {
            std::lock_guard lock(mutex);
            if (!command.empty()) reply.reset();
        }
        if (!command.empty()) Send(command);
        std::unique_lock lock(mutex);
        replied.wait_for(lock, time, [this] { return reply.has_value() || gone; });
        if (reply && reply->first == wanted) return true;
        if (error)
            *error = reply && reply->first == protocol::Type::Error ? reply->second
                : "The " + options.name + " helper did not answer. " + options.advice;
        return false;
    }

    void Close() {
        Send("quit");
        {
            std::lock_guard lock(writing);
            CloseIf(toHelper);
        }
#ifdef _WIN32
        if (process && WaitForSingleObject(process, 5000) == WAIT_TIMEOUT) TerminateProcess(process, 1);   // stuck in the API
        if (reader.joinable()) reader.join();
        CloseIf(fromHelper);
        CloseIf(process);
#else
        if (process > 0) {
            int status = 0;
            pid_t ended = 0;
            for (int n = 0; n < 500 && (ended = ::waitpid(process, &status, WNOHANG)) == 0; ++n) ::usleep(10000);
            if (ended == 0) {   // stuck in the library
                ::kill(process, SIGKILL);
                ::waitpid(process, &status, 0);
            }
        }
        if (reader.joinable()) reader.join();
        CloseIf(fromHelper);
        process = 0;
#endif
        reply.reset();
        gone = false;
    }
};

Client::Client(Options options) : _impl(std::make_unique<Impl>()) { _impl->options = std::move(options); }

Client::~Client() {
    Stop();
    _impl->Close();
}

bool Client::IsOpen() const { return _impl->process != 0; }

bool Client::Open(std::string* error, std::string* details) {
    Impl& d = *_impl;
    if (d.process) return true;
#ifdef _WIN32
    if (GetFileAttributesW(d.options.helperPath.c_str()) == INVALID_FILE_ATTRIBUTES) {
        if (error)
            *error = d.options.name + " support is not installed. Run the Transmission One SDR installer again and tick \""
                + d.options.name + " support\".";
        return false;
    }
#else
    if (::access(std::filesystem::path(d.options.helperPath).c_str(), X_OK) != 0) {
        if (error) *error = d.options.name + " support is not installed. It may not be available on Linux yet.";
        return false;
    }
#endif
    if (!d.Launch()) {
        if (error) *error = "The " + d.options.name + " helper program could not be started.";
        d.Close();
        return false;
    }
    if (!d.Ask({}, protocol::Type::Ready, error)) {
        d.Close();
        return false;
    }
    const std::string ready = d.reply->second;
    const auto space = ready.find(' ');
    if (ready.substr(0, space) != protocol::kVersion) {
        if (error) *error = "The " + d.options.name + " helper does not match this version of the program. Run the installer again.";
        d.Close();
        return false;
    }
    if (details) *details = space == std::string::npos ? std::string() : ready.substr(space + 1);
    return true;
}

bool Client::Start(const std::string& command, Block block, std::string* error) {
    Stop();
    Impl& d = *_impl;
    if (!d.process) {
        if (error) *error = "The " + d.options.name + " receiver is not open";
        return false;
    }
    {
        std::lock_guard lock(d.delivering);
        d.block = std::move(block);
    }
    if (!d.Ask(command, protocol::Type::Started, error)) {
        Stop();
        return false;
    }
    return true;
}

void Client::Stop() {
    Impl& d = *_impl;
    {
        std::lock_guard lock(d.delivering);
        if (!d.block) return;
        d.block = nullptr;
    }
    std::string ignored;
    d.Ask("stop", protocol::Type::Stopped, &ignored, kStopTime);
}

void Client::Send(const std::string& command) { _impl->Send(command); }

void Client::OnOverloadChanged(std::function<void(bool)> callback) { _impl->onOverload = std::move(callback); }

void Client::OnWide(std::function<void(const std::vector<char>&)> callback) {
    std::lock_guard lock(_impl->delivering);
    _impl->onWide = std::move(callback);
}

void Client::Close() { _impl->Close(); }

} // namespace hl2::helper
