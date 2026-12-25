#pragma once

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <avrt.h>
#pragma comment(lib, "avrt.lib")
#endif

namespace hl2::audio {

/// Registers the calling thread with the Windows multimedia scheduler for as long as the object lives, so a busy PC is less likely
/// to delay it (performance audit 2026-12-14, finding 4). The task is "Pro Audio" for the sound-card threads and the two transmit
/// threads, and the gentler "Audio" for the radio receive threads, which also do the receive processing. It does nothing if Windows
/// refuses (or names no such task), and on other systems. Create it on the thread that is to be helped, after any COM set-up.
class ProAudioThread {
public:
    explicit ProAudioThread([[maybe_unused]] const wchar_t* taskName = L"Pro Audio") {
#ifdef _WIN32
        DWORD taskIndex = 0;
        _handle = AvSetMmThreadCharacteristicsW(taskName, &taskIndex);
#endif
    }
    ~ProAudioThread() {
#ifdef _WIN32
        if (_handle) AvRevertMmThreadCharacteristics(_handle);
#endif
    }
    ProAudioThread(const ProAudioThread&) = delete;
    ProAudioThread& operator=(const ProAudioThread&) = delete;
    [[nodiscard]] bool Active() const { return _handle != nullptr; }

private:
#ifdef _WIN32
    HANDLE _handle = nullptr;
#else
    void* _handle = nullptr;
#endif
};

} // namespace hl2::audio
