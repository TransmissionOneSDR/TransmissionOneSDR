#include "server.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

#include "protocol.hpp"   // sdrplay_helper/

namespace t1helper {
namespace {

namespace protocol = t1sdrplay::protocol;

struct Output {
    HANDLE handle = INVALID_HANDLE_VALUE;
    std::mutex mutex;

    void Write(const void* data, std::size_t size) {
        const char* p = static_cast<const char*>(data);
        while (size > 0) {
            DWORD written = 0;
            if (!WriteFile(handle, p, static_cast<DWORD>(size), &written, nullptr) || written == 0) return;   // the program has gone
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

} // namespace

std::wstring Option(int argc, wchar_t** argv, const wchar_t* name) {
    for (int n = 1; n + 1 < argc; n += 2)
        if (std::wcscmp(argv[n], name) == 0) return argv[n + 1];
    return {};
}

int Serve(const Radio& radio) {
    const HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    Output output;
    // Keep our own copy of the output and point the usual one at nothing, so a library that prints cannot break the messages.
    if (!DuplicateHandle(GetCurrentProcess(), GetStdHandle(STD_OUTPUT_HANDLE), GetCurrentProcess(), &output.handle, 0, FALSE, DUPLICATE_SAME_ACCESS))
        return 2;
    FILE* ignored = nullptr;
    (void)freopen_s(&ignored, "NUL", "w", stdout);
    SetStdHandle(STD_OUTPUT_HANDLE, CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr));

    std::string error, details;
    if (!radio.open(&error, &details)) {
        output.SendText(protocol::Type::Error, error);
        return 1;
    }
    radio.onOverload([&output](bool overload) {
        const char value = overload ? 1 : 0;
        output.Send(protocol::Type::Overload, &value, 1);
    });
    output.SendText(protocol::Type::Ready, details.empty() ? std::string(protocol::kVersion) : std::string(protocol::kVersion) + " " + details);

    std::vector<hl2::protocol2::IqSampleF> joined;   // used by the receiver's own thread only
    const auto deliver = [&output, &joined](const Radio::Batch& batch) {
        joined.clear();
        for (const auto& one : batch) joined.insert(joined.end(), one.begin(), one.end());
        output.Send(protocol::Type::FloatSamples, joined.data(), joined.size() * sizeof(hl2::protocol2::IqSampleF));
    };

    std::string pending;
    for (;;) {
        char chunk[256];
        DWORD read = 0;
        if (!ReadFile(input, chunk, sizeof chunk, &read, nullptr) || read == 0) break;
        pending.append(chunk, read);
        for (std::size_t end = pending.find('\n'); end != std::string::npos; end = pending.find('\n')) {
            const std::string line = pending.substr(0, end);
            pending.erase(0, end + 1);
            if (line == "quit") {
                radio.stop();
                return 0;
            }
            if (line.rfind("start ", 0) == 0) {
                if (radio.start(std::clamp(std::atoi(line.c_str() + 6), 1, 2), deliver, &error)) output.Send(protocol::Type::Started);
                else output.SendText(protocol::Type::Error, error);
            } else if (line == "stop") {
                radio.stop();
                output.Send(protocol::Type::Stopped);
            } else if (line.rfind("freq ", 0) == 0) {
                char* rest = nullptr;
                const auto hz = static_cast<std::uint32_t>(std::strtoul(line.c_str() + 5, &rest, 10));
                radio.frequency(std::atoi(rest), hz);
            } else if (line.rfind("atten ", 0) == 0) {
                radio.attenuation(std::atoi(line.c_str() + 6));
            }
        }
    }
    radio.stop();
    return 0;
}

} // namespace t1helper
