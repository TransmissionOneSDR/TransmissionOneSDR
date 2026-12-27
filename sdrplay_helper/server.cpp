// SPDX-License-Identifier: MIT
#include "server.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#ifndef _WIN32
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <unistd.h>
#endif

#include "api.hpp"   // on Windows, brings windows.h
#include "device.hpp"
#include "protocol.hpp"

namespace t1sdrplay {
namespace {

struct Output {
#ifdef _WIN32
    HANDLE handle = INVALID_HANDLE_VALUE;
#else
    int handle = -1;
#endif
    std::mutex mutex;

    void Write(const void* data, std::size_t size) {
        const char* p = static_cast<const char*>(data);
        while (size > 0) {
#ifdef _WIN32
            DWORD written = 0;
            if (!WriteFile(handle, p, static_cast<DWORD>(size), &written, nullptr) || written == 0) return;   // the program has gone
#else
            const ssize_t written = ::write(handle, p, size);
            if (written < 0 && errno == EINTR) continue;
            if (written <= 0) return;   // the program has gone
#endif
            p += written;
            size -= written;
        }
    }
    void Send(protocol::Type type, const void* payload = nullptr, std::size_t length = 0) {
        const protocol::Header header{static_cast<std::uint32_t>(type), static_cast<std::uint32_t>(length)};
        std::lock_guard lock(mutex);
        Write(&header, sizeof header);
        if (length) Write(payload, length);
    }
    void SendText(protocol::Type type, const std::string& text) { Send(type, text.data(), text.size()); }
};

Settings Parse(int argc, char** argv) {
    Settings s;
    for (int n = 1; n + 1 < argc; n += 2) {
        const std::string name = argv[n];
        const std::string value = argv[n + 1];
        const int number = std::atoi(value.c_str());
        if (name == "--mode") { s.wideband = value == "dab"; s.adsb = value == "adsb"; }
        else if (name == "--gain") s.gainReductionDb = std::clamp(number, 20, 59);
        else if (name == "--lna") s.lnaState = std::clamp(number, 0, 9);
        else if (name == "--antenna") s.antenna = std::clamp(number, 0, 2);
        else if (name == "--bias") s.biasTee = number != 0;
        else if (name == "--ppm") s.ppm = std::clamp(number, -200, 200);
        else if (name == "--fmnotch") s.fmNotch = number != 0;
        else if (name == "--dabnotch") s.dabNotch = number != 0;
    }
    return s;
}

} // namespace

int RunServer(int argc, char** argv, const Api* api) {
#ifdef _WIN32
    const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    Output output;
    // Keep our own copy of the output and point the usual one at nothing, so a library that prints cannot break the messages.
    if (!DuplicateHandle(GetCurrentProcess(), GetStdHandle(STD_OUTPUT_HANDLE), GetCurrentProcess(), &output.handle, 0, FALSE, DUPLICATE_SAME_ACCESS))
        return 2;
    FILE* ignored = nullptr;
    (void)freopen_s(&ignored, "NUL", "w", stdout);
    SetStdHandle(STD_OUTPUT_HANDLE, CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr));
#else
    std::signal(SIGPIPE, SIG_IGN);
    Output output;
    // Keep our own copy of the output and point the usual one at nothing, so a library that prints cannot break the messages.
    output.handle = ::fcntl(1, F_DUPFD_CLOEXEC, 3);
    const int nothing = ::open("/dev/null", O_WRONLY);
    if (output.handle < 0 || nothing < 0 || ::dup2(nothing, 1) < 0) return 2;
    ::close(nothing);
#endif

    Device device(Parse(argc, argv), api);
    std::string error;
    if (!device.Open(&error)) {
        output.SendText(protocol::Type::Error, error);
        return 1;
    }
    device.OnOverloadChanged([&output](bool overload) {
        const char value = overload ? 1 : 0;
        output.Send(protocol::Type::Overload, &value, 1);
    });
    device.OnWideSpectrum([&output](double centreHz, double spanHz, const std::vector<float>& db) {
        const double where[2] = {centreHz, spanHz};
        std::vector<char> payload(sizeof where + db.size() * sizeof(float));
        std::memcpy(payload.data(), where, sizeof where);
        std::memcpy(payload.data() + sizeof where, db.data(), db.size() * sizeof(float));
        output.Send(protocol::Type::Wide, payload.data(), payload.size());
    });
    output.SendText(protocol::Type::Ready, protocol::kVersion);

    std::string pending;
    for (;;) {
        char chunk[256];
#ifdef _WIN32
        DWORD read = 0;
        if (!ReadFile(input, chunk, sizeof chunk, &read, nullptr) || read == 0) break;
#else
        const ssize_t read = ::read(0, chunk, sizeof chunk);
        if (read < 0 && errno == EINTR) continue;
        if (read <= 0) break;
#endif
        pending.append(chunk, read);
        for (std::size_t end = pending.find('\n'); end != std::string::npos; end = pending.find('\n')) {
            const std::string line = pending.substr(0, end);
            pending.erase(0, end + 1);
            if (line == "quit") {
                device.Stop();
                return 0;
            }
            if (line == "start") {
                const bool started = device.Start([&output](const std::vector<std::int16_t>& iq) {
                    output.Send(protocol::Type::Samples, iq.data(), iq.size() * sizeof(std::int16_t));
                }, &error);
                if (started) output.Send(protocol::Type::Started);
                else output.SendText(protocol::Type::Error, error);
            } else if (line == "stop") {
                device.Stop();
                output.Send(protocol::Type::Stopped);
            } else if (line.rfind("freq ", 0) == 0) {
                device.SetFrequencyHz(static_cast<std::uint32_t>(std::strtoul(line.c_str() + 5, nullptr, 10)));
            } else if (line.rfind("wide ", 0) == 0) {
                device.SetWideView(line.substr(5) == "1");
            } else if (line.rfind("atten ", 0) == 0) {
                device.SetAttenuationDb(std::atoi(line.c_str() + 6));
            }
        }
    }
    device.Stop();
    return 0;
}

} // namespace t1sdrplay
