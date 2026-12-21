#include "audio_file_decoder.hpp"

#include <algorithm>
#include <cstring>

#include <QDir>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")

namespace hl2::gui {

namespace {
template <typename T>
void ReleaseCom(T*& p) {
    if (p) {
        p->Release();
        p = nullptr;
    }
}
constexpr UINT32 kRate = 48000;
} // namespace

bool DecodeAudioFileToMono48k(const QString& path, std::vector<float>& out, QString& error, double maxSeconds, bool* truncated) {
    out.clear();
    if (truncated) *truncated = false;

    // COM may already be set up by Qt on this thread (in a different mode); that is fine - only undo what this call did.
    const HRESULT comResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool comInitialised = SUCCEEDED(comResult);
    bool started = false;
    IMFSourceReader* reader = nullptr;
    IMFMediaType* wanted = nullptr;
    IMFMediaType* actual = nullptr;
    bool ok = false;

    do {
        HRESULT hr = MFStartup(MF_VERSION, MFSTARTUP_LITE);
        if (FAILED(hr)) { error = "Windows media services could not be started."; break; }
        started = true;

        const QString native = QDir::toNativeSeparators(path);
        hr = MFCreateSourceReaderFromURL(reinterpret_cast<LPCWSTR>(native.utf16()), nullptr, &reader);
        if (FAILED(hr)) { error = "That file could not be opened as audio. Try an MP3 or WAV file."; break; }

        reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
        reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), TRUE);

        // Ask Windows for 48 kHz mono float; it inserts the decoder, resampler and channel mixer as needed.
        if (FAILED(MFCreateMediaType(&wanted))) { error = "Windows media services failed."; break; }
        wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        wanted->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_Float);
        wanted->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 1);
        wanted->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, kRate);
        wanted->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 32);
        wanted->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
        wanted->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, kRate * 4);
        wanted->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
        hr = reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), nullptr, wanted);
        if (FAILED(hr)) { error = "That file does not contain audio this program can read."; break; }

        UINT32 channels = 1;
        if (SUCCEEDED(reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), &actual)) && actual) {
            actual->GetUINT32(MF_MT_AUDIO_NUM_CHANNELS, &channels);
        }
        channels = std::max<UINT32>(channels, 1);

        const size_t limit = static_cast<size_t>(maxSeconds * kRate);
        bool done = false;
        while (!done) {
            DWORD flags = 0;
            IMFSample* sample = nullptr;
            hr = reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM), 0, nullptr, &flags, nullptr, &sample);
            if (FAILED(hr)) { error = "The audio in that file could not be decoded."; break; }
            if (flags & MF_SOURCE_READERF_ENDOFSTREAM) { ReleaseCom(sample); ok = true; break; }
            if (!sample) continue;
            IMFMediaBuffer* buffer = nullptr;
            if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buffer)) && buffer) {
                BYTE* data = nullptr;
                DWORD length = 0;
                if (SUCCEEDED(buffer->Lock(&data, nullptr, &length))) {
                    const size_t frames = length / (sizeof(float) * channels);
                    const float* samples = reinterpret_cast<const float*>(data);
                    for (size_t f = 0; f < frames; ++f) {
                        if (out.size() >= limit) {
                            if (truncated) *truncated = true;
                            done = true;
                            ok = true;
                            break;
                        }
                        float sum = 0.0f;
                        for (UINT32 c = 0; c < channels; ++c) sum += samples[f * channels + c];
                        out.push_back(sum / static_cast<float>(channels));
                    }
                    buffer->Unlock();
                }
            }
            ReleaseCom(buffer);
            ReleaseCom(sample);
        }
        if (ok && out.empty()) { ok = false; error = "That file contains no audio."; }
    } while (false);

    ReleaseCom(actual);
    ReleaseCom(wanted);
    ReleaseCom(reader);
    if (started) MFShutdown();
    if (comInitialised) CoUninitialize();
    if (!ok) out.clear();
    return ok;
}

} // namespace hl2::gui
