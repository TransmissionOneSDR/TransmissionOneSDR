#include "mp3_encoder.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <wrl/client.h>

namespace hl2::gui {

namespace {

using Microsoft::WRL::ComPtr;

bool Fail(std::string* error, const std::string& what, HRESULT hr) {
    if (error) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), " (0x%08lX)", static_cast<unsigned long>(hr));
        *error = what + buf;
    }
    return false;
}

// Reads the sample rate and the start/length of the "data" chunk of a mono 16-bit PCM WAV.
bool ReadWavLayout(std::ifstream& f, std::uint32_t& rate, std::uint64_t& dataStart, std::uint32_t& dataBytes) {
    char riff[12];
    if (!f.read(riff, 12) || std::string(riff, 4) != "RIFF") return false;
    bool haveFmt = false;
    while (f) {
        char id[4];
        std::uint32_t size = 0;
        if (!f.read(id, 4) || !f.read(reinterpret_cast<char*>(&size), 4)) return false;
        if (std::string(id, 4) == "fmt ") {
            if (size < 16) return false;
            std::vector<char> fmt(size);
            if (!f.read(fmt.data(), size)) return false;
            std::uint16_t tag = 0, channels = 0, bits = 0;
            std::memcpy(&tag, fmt.data(), 2);
            std::memcpy(&channels, fmt.data() + 2, 2);
            std::memcpy(&rate, fmt.data() + 4, 4);
            std::memcpy(&bits, fmt.data() + 14, 2);
            if (tag != 1 || channels != 1 || bits != 16) return false;
            haveFmt = true;
        } else if (std::string(id, 4) == "data") {
            dataStart = static_cast<std::uint64_t>(f.tellg());
            dataBytes = size;
            return haveFmt;
        } else {
            f.seekg(size + (size & 1), std::ios::cur);
        }
    }
    return false;
}

} // namespace

bool EncodeWavToMp3(const std::filesystem::path& wavPath, const std::filesystem::path& mp3Path, int kbps, std::string* error, const std::atomic<bool>* cancel, int* usedKbps) {
    std::ifstream wav(wavPath, std::ios::binary);
    if (!wav) return Fail(error, "Could not open the WAV file", E_FAIL);
    std::uint32_t rate = 0;
    std::uint64_t dataStart = 0;
    std::uint32_t dataBytes = 0;
    if (!ReadWavLayout(wav, rate, dataStart, dataBytes)) return Fail(error, "Not a mono 16-bit WAV file", E_FAIL);
    if (dataBytes == 0) return Fail(error, "The WAV file holds no audio", E_FAIL);
    if (rate != 44100 && rate != 48000) return Fail(error, "The MP3 encoder needs 44.1 or 48 kHz audio", E_FAIL);
    std::vector<int> candidates;   // bitrates to try, best first
    if (kbps <= 0) candidates = {320, 256, 224, 192, 160, 128, 112, 96, 80, 64, 48, 32};
    else candidates = {std::clamp(kbps, 32, 320)};

    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool comOwned = SUCCEEDED(com);
    HRESULT hr = MFStartup(MF_VERSION);
    bool ok = false;
    if (FAILED(hr)) {
        Fail(error, "Could not start Media Foundation", hr);
    } else {
        do {
            ComPtr<IMFAttributes> attrs;
            hr = MFCreateAttributes(&attrs, 1);
            if (FAILED(hr)) { Fail(error, "MFCreateAttributes failed", hr); break; }
            attrs->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MP3);

            ComPtr<IMFSinkWriter> writer;
            DWORD streamIndex = 0;
            int chosenKbps = 0;
            for (int candidate : candidates) {   // the first bitrate the encoder accepts (the list is best first)
                writer.Reset();
                hr = MFCreateSinkWriterFromURL(mp3Path.c_str(), nullptr, attrs.Get(), &writer);
                if (FAILED(hr)) { Fail(error, "Could not create the MP3 file", hr); chosenKbps = -1; break; }
                ComPtr<IMFMediaType> outType;
                MFCreateMediaType(&outType);
                outType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
                outType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_MP3);
                outType->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, rate);
                outType->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 1);
                outType->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, static_cast<UINT32>(candidate * 1000 / 8));
                outType->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 1);
                hr = writer->AddStream(outType.Get(), &streamIndex);
                if (FAILED(hr)) continue;
                // The encoder accepts some bitrates only for some channel layouts: the real test is whether the PCM input can be connected to it.
                ComPtr<IMFMediaType> inType;
                MFCreateMediaType(&inType);
                inType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
                inType->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
                inType->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
                inType->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, rate);
                inType->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 1);
                inType->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 2);
                inType->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, rate * 2);
                hr = writer->SetInputMediaType(streamIndex, inType.Get(), nullptr);
                if (SUCCEEDED(hr)) { chosenKbps = candidate; break; }
            }
            if (chosenKbps < 0) break;   // the file could not be created: that error is already reported
            if (chosenKbps == 0) {
                if (SUCCEEDED(hr)) hr = E_FAIL;
                Fail(error, "The Windows MP3 encoder is not available or rejected the settings", hr);
                break;
            }
            if (usedKbps) *usedKbps = chosenKbps;

            hr = writer->BeginWriting();
            if (FAILED(hr)) { Fail(error, "Could not start encoding", hr); break; }

            wav.clear();
            wav.seekg(static_cast<std::streamoff>(dataStart));
            std::vector<char> chunk(static_cast<size_t>(rate) * 2);   // one second
            std::uint64_t remaining = dataBytes;
            LONGLONG timeHns = 0;
            bool writeFailed = false;
            while (remaining > 0) {
                if (cancel && cancel->load(std::memory_order_relaxed)) { Fail(error, "Cancelled", E_ABORT); writeFailed = true; break; }
                const size_t want = static_cast<size_t>(std::min<std::uint64_t>(remaining, chunk.size()));
                wav.read(chunk.data(), static_cast<std::streamsize>(want));
                const size_t got = static_cast<size_t>(wav.gcount());
                if (got == 0) break;
                ComPtr<IMFMediaBuffer> buffer;
                hr = MFCreateMemoryBuffer(static_cast<DWORD>(got), &buffer);
                if (FAILED(hr)) { Fail(error, "Out of memory while encoding", hr); writeFailed = true; break; }
                BYTE* dst = nullptr;
                buffer->Lock(&dst, nullptr, nullptr);
                std::memcpy(dst, chunk.data(), got);
                buffer->Unlock();
                buffer->SetCurrentLength(static_cast<DWORD>(got));
                ComPtr<IMFSample> sample;
                MFCreateSample(&sample);
                sample->AddBuffer(buffer.Get());
                const LONGLONG duration = static_cast<LONGLONG>(got / 2) * 10000000LL / rate;
                sample->SetSampleTime(timeHns);
                sample->SetSampleDuration(duration);
                timeHns += duration;
                hr = writer->WriteSample(streamIndex, sample.Get());
                if (FAILED(hr)) { Fail(error, "Encoding failed", hr); writeFailed = true; break; }
                remaining -= got;
            }
            if (writeFailed) break;
            hr = writer->Finalize();
            if (FAILED(hr)) { Fail(error, "Could not finish the MP3 file", hr); break; }
            ok = true;
        } while (false);
        MFShutdown();
    }
    if (comOwned) CoUninitialize();
    if (!ok) {
        std::error_code ec;
        std::filesystem::remove(mp3Path, ec);   // never leave a half-written file behind
    }
    return ok;
}

} // namespace hl2::gui
