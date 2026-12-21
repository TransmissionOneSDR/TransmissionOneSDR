#include "stream_encoders.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <thread>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <codecapi.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mftransform.h>
#include <strmif.h>
#include <wrl/client.h>

namespace hl2::gui {

namespace {

using Microsoft::WRL::ComPtr;

void SetError(std::string* error, const std::string& what, HRESULT hr) {
    if (!error) return;
    char buf[32];
    std::snprintf(buf, sizeof(buf), " (0x%08lX)", static_cast<unsigned long>(hr));
    *error = what + buf;
}

std::string NarrowName(const wchar_t* wide) {
    if (!wide) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return {};
    std::string s(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide, -1, s.data(), n, nullptr, nullptr);
    return s;
}

// Media Foundation must be started once per process before any of this; it is reference counted, so every encoder starts and stops it.
struct MfSession {
    bool ok = false;
    MfSession() { ok = SUCCEEDED(MFStartup(MF_VERSION)); }
    ~MfSession() {
        if (ok) MFShutdown();
    }
};

struct Candidate {
    ComPtr<IMFActivate> activate;
    std::string name;
    // Loading an encoder is not free (and takes graphics card resources), so it is done only for the one being tried.
    ComPtr<IMFTransform> Activate() const {
        ComPtr<IMFTransform> transform;
        if (activate) activate->ActivateObject(IID_PPV_ARGS(&transform));
        return transform;
    }
};

// Every encoder of `category` that makes `outputSubtype`: the synchronous software ones, or the hardware ones (graphics card).
std::vector<Candidate> ListEncoders(const GUID& category, const GUID& majorType, const GUID& outputSubtype, bool hardware) {
    MFT_REGISTER_TYPE_INFO output{majorType, outputSubtype};
    IMFActivate** activates = nullptr;
    UINT32 count = 0;
    const UINT32 flags = (hardware ? MFT_ENUM_FLAG_HARDWARE : MFT_ENUM_FLAG_SYNCMFT) | MFT_ENUM_FLAG_SORTANDFILTER;
    std::vector<Candidate> found;
    if (SUCCEEDED(MFTEnumEx(category, flags, nullptr, &output, &activates, &count))) {
        for (UINT32 i = 0; i < count; ++i) {
            Candidate c;
            WCHAR* name = nullptr;
            UINT32 nameLength = 0;
            if (SUCCEEDED(activates[i]->GetAllocatedString(MFT_FRIENDLY_NAME_Attribute, &name, &nameLength))) {
                c.name = NarrowName(name);
                CoTaskMemFree(name);
            }
            c.activate.Attach(activates[i]);   // the vector owns the activation objects now
            found.push_back(std::move(c));
        }
        CoTaskMemFree(activates);
    }
    return found;
}

ComPtr<IMFTransform> FindEncoder(const GUID& category, const GUID& majorType, const GUID& outputSubtype) {
    for (const Candidate& c : ListEncoders(category, majorType, outputSubtype, false)) {
        if (ComPtr<IMFTransform> transform = c.Activate()) return transform;
    }
    return nullptr;
}

ComPtr<IMFSample> MakeSample(const void* data, DWORD bytes, std::int64_t timeHns, std::int64_t durationHns) {
    ComPtr<IMFMediaBuffer> buffer;
    if (FAILED(MFCreateMemoryBuffer(bytes, &buffer))) return nullptr;
    BYTE* dst = nullptr;
    if (FAILED(buffer->Lock(&dst, nullptr, nullptr))) return nullptr;
    std::memcpy(dst, data, bytes);
    buffer->Unlock();
    buffer->SetCurrentLength(bytes);
    ComPtr<IMFSample> sample;
    if (FAILED(MFCreateSample(&sample))) return nullptr;
    sample->AddBuffer(buffer.Get());
    sample->SetSampleTime(timeHns);
    sample->SetSampleDuration(durationHns);
    return sample;
}

// One ProcessOutput call; a finished sample is handed to `onSample` as (bytes, time, isKeyframe). Returns the call's HRESULT.
template <typename Fn>
HRESULT ProduceOne(IMFTransform* mft, DWORD outputBytes, bool mftProvidesSamples, Fn&& onSample) {
    MFT_OUTPUT_DATA_BUFFER out{};
    ComPtr<IMFSample> own;
    if (!mftProvidesSamples) {
        ComPtr<IMFMediaBuffer> buffer;
        if (FAILED(MFCreateMemoryBuffer(std::max<DWORD>(outputBytes, 4096), &buffer))) return E_OUTOFMEMORY;
        if (FAILED(MFCreateSample(&own))) return E_OUTOFMEMORY;
        own->AddBuffer(buffer.Get());
        out.pSample = own.Get();
    }
    DWORD status = 0;
    const HRESULT hr = mft->ProcessOutput(0, 1, &out, &status);
    ComPtr<IMFSample> produced;
    if (mftProvidesSamples && out.pSample) produced.Attach(out.pSample);
    else if (out.pSample) produced = own;
    if (out.pEvents) out.pEvents->Release();
    if (FAILED(hr) || !produced) return hr;
    ComPtr<IMFMediaBuffer> flat;
    if (FAILED(produced->ConvertToContiguousBuffer(&flat))) return S_OK;
    BYTE* data = nullptr;
    DWORD length = 0;
    if (FAILED(flat->Lock(&data, nullptr, &length))) return S_OK;
    LONGLONG time = 0;
    produced->GetSampleTime(&time);
    UINT32 clean = 0;
    produced->GetUINT32(MFSampleExtension_CleanPoint, &clean);
    onSample(data, length, static_cast<std::int64_t>(time), clean != 0);
    flat->Unlock();
    return S_OK;
}

// Pulls every finished output sample from a synchronous `mft`.
template <typename Fn>
void DrainOutput(IMFTransform* mft, DWORD outputBytes, bool mftProvidesSamples, Fn&& onSample) {
    while (true) {
        const HRESULT hr = ProduceOne(mft, outputBytes, mftProvidesSamples, onSample);
        if (FAILED(hr)) return;   // MF_E_TRANSFORM_NEED_MORE_INPUT is the normal end
    }
}

class MfH264Encoder final : public H264Encoder {
public:
    // A graphics card encoder runs threads of its own: it is told to stop and shut down before it is let go.
    ~MfH264Encoder() override {
        if (!_mft) return;
        _mft->ProcessMessage(MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0);
        _mft->ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH, 0);
        _mft->ProcessMessage(MFT_MESSAGE_NOTIFY_END_STREAMING, 0);
        _pending.Reset();
        _events.Reset();
        _api.Reset();
        ComPtr<IMFShutdown> shutdown;
        if (SUCCEEDED(_mft.As(&shutdown))) shutdown->Shutdown();
    }

    bool Init(int width, int height, int fps, int kbps, int keyframeSeconds, bool preferHardware, std::string* error) {
        if (!_mf.ok) { SetError(error, "Could not start Media Foundation", E_FAIL); return false; }
        if (width % 2 || height % 2 || width < 128 || height < 96) { SetError(error, "Bad video size", E_INVALIDARG); return false; }
        _width = width;
        _height = height;
        _fps = fps;
        _frameHns = 10000000LL / fps;
        std::string lastError = "Windows has no H.264 encoder available";
        if (preferHardware) {
            for (Candidate& c : ListEncoders(MFT_CATEGORY_VIDEO_ENCODER, MFMediaType_Video, MFVideoFormat_H264, true)) {
                ComPtr<IMFTransform> transform = c.Activate();
                if (transform && Configure(transform, width, height, fps, kbps, keyframeSeconds, &lastError)) {
                    _name = c.name.empty() ? "Graphics card H.264 encoder" : c.name;
                    _hardware = true;
                    return true;
                }
            }
        }
        auto software = ListEncoders(MFT_CATEGORY_VIDEO_ENCODER, MFMediaType_Video, MFVideoFormat_H264, false);
        for (Candidate& c : software) {
            ComPtr<IMFTransform> transform = c.Activate();
            if (transform && Configure(transform, width, height, fps, kbps, keyframeSeconds, &lastError)) {
                _name = c.name.empty() ? "Windows software H.264 encoder" : c.name;
                _hardware = false;
                return true;
            }
        }
        if (error) *error = lastError;
        return false;
    }

    std::string Name() const override { return _name; }
    bool IsHardware() const override { return _hardware; }
    int DroppedPictures() const override { return _dropped; }

    std::vector<EncodedVideoFrame> Poll() override {
        std::vector<EncodedVideoFrame> result;
        if (_events) {
            PumpEvents(result);
            SubmitPending();
        }
        return result;
    }

    std::vector<EncodedVideoFrame> Encode(const std::uint8_t* nv12, std::int64_t timeHns, bool forceKeyframe) override {
        std::vector<EncodedVideoFrame> result;
        if (forceKeyframe && _api) {
            VARIANT v;
            VariantInit(&v);
            v.vt = VT_UI4;
            v.ulVal = 1;
            _api->SetValue(&CODECAPI_AVEncVideoForceKeyFrame, &v);
        }
        const DWORD bytes = static_cast<DWORD>(_width) * _height * 3 / 2;
        ComPtr<IMFSample> sample = MakeSample(nv12, bytes, timeHns, _frameHns);
        if (!sample) return result;
        auto collect = [&](const BYTE* d, DWORD n, std::int64_t t, bool key) { result.push_back({std::vector<std::uint8_t>(d, d + n), key, t}); };
        if (_events) return EncodeAsync(sample.Get(), result);
        HRESULT hr = _mft->ProcessInput(0, sample.Get(), 0);
        if (hr == MF_E_NOTACCEPTING) {   // drain first, then retry once
            DrainOutput(_mft.Get(), _outputBytes, _providesSamples, collect);
            hr = _mft->ProcessInput(0, sample.Get(), 0);
        }
        if (FAILED(hr)) return result;
        DrainOutput(_mft.Get(), _outputBytes, _providesSamples, collect);
        return result;
    }

private:
    // Hardware encoders are asynchronous: they announce "I need input" and "I have output" as events.
    std::vector<EncodedVideoFrame> EncodeAsync(IMFSample* sample, std::vector<EncodedVideoFrame>& result) {
        PumpEvents(result);
        SubmitPending();
        if (_needInput > 0 && SUCCEEDED(_mft->ProcessInput(0, sample, 0))) {
            --_needInput;
        } else {
            // The encoder is not ready for a picture at this very moment (never waited for: the worker also carries the audio). The picture is kept for
            // the next opening; only if another one arrives first is the older one dropped.
            if (_pending) ++_dropped;
            _pending = sample;
        }
        PumpEvents(result);
        SubmitPending();
        return result;
    }

    void SubmitPending() {
        if (_pending && _needInput > 0 && SUCCEEDED(_mft->ProcessInput(0, _pending.Get(), 0))) {
            --_needInput;
            _pending.Reset();
        }
    }

    // Handles every event the encoder has queued: it asks for input, or has a finished frame.
    void PumpEvents(std::vector<EncodedVideoFrame>& result) {
        auto collect = [&](const BYTE* d, DWORD n, std::int64_t t, bool key) { result.push_back({std::vector<std::uint8_t>(d, d + n), key, t}); };
        for (;;) {
            ComPtr<IMFMediaEvent> event;
            if (FAILED(_events->GetEvent(MF_EVENT_FLAG_NO_WAIT, &event))) break;
            MediaEventType type = MEUnknown;
            event->GetType(&type);
            if (type == METransformNeedInput) ++_needInput;
            else if (type == METransformHaveOutput) ProduceOne(_mft.Get(), _outputBytes, _providesSamples, collect);
        }
    }

    bool Configure(const ComPtr<IMFTransform>& mft, int width, int height, int fps, int kbps, int keyframeSeconds, std::string* error) {
        _mft = mft;
        _api.Reset();
        _events.Reset();
        _needInput = 0;
        // A hardware encoder is asynchronous and must be unlocked before anything else is set on it.
        ComPtr<IMFAttributes> attributes;
        if (SUCCEEDED(_mft->GetAttributes(&attributes)) && attributes) {
            UINT32 isAsync = 0;
            attributes->GetUINT32(MF_TRANSFORM_ASYNC, &isAsync);
            if (isAsync) {
                attributes->SetUINT32(MF_TRANSFORM_ASYNC_UNLOCK, TRUE);
                _mft.As(&_events);
            }
            attributes->SetUINT32(MF_LOW_LATENCY, TRUE);
        }

        ComPtr<ICodecAPI> api;
        if (SUCCEEDED(_mft.As(&api))) {   // settings that must come before the media types
            VARIANT v;
            VariantInit(&v);
            v.vt = VT_UI4;
            v.ulVal = eAVEncCommonRateControlMode_CBR;
            api->SetValue(&CODECAPI_AVEncCommonRateControlMode, &v);
            v.ulVal = static_cast<ULONG>(kbps) * 1000;
            api->SetValue(&CODECAPI_AVEncCommonMeanBitRate, &v);
            v.ulVal = static_cast<ULONG>(fps * std::max(1, keyframeSeconds));
            api->SetValue(&CODECAPI_AVEncMPVGOPSize, &v);
            v.ulVal = 0;
            api->SetValue(&CODECAPI_AVEncMPVDefaultBPictureCount, &v);
            VARIANT on;
            VariantInit(&on);
            on.vt = VT_BOOL;
            on.boolVal = VARIANT_TRUE;
            api->SetValue(&CODECAPI_AVLowLatencyMode, &on);
            _api = api;
        }

        ComPtr<IMFMediaType> out;
        MFCreateMediaType(&out);
        out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        out->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_H264);
        out->SetUINT32(MF_MT_AVG_BITRATE, static_cast<UINT32>(kbps) * 1000);
        MFSetAttributeSize(out.Get(), MF_MT_FRAME_SIZE, width, height);
        MFSetAttributeRatio(out.Get(), MF_MT_FRAME_RATE, fps, 1);
        MFSetAttributeRatio(out.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        out->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        out->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_High);
        // The H.264 level caps both the picture size and the macroblocks per second (a macroblock is 16 x 16 pixels):
        // 4.2 holds 1080p60, 5.0 holds 1440p30, 5.1 holds 1440p60 and 4K30, 5.2 holds 4K60.
        const long long frameMacroblocks = static_cast<long long>((width + 15) / 16) * ((height + 15) / 16);
        const long long macroblocksPerSecond = frameMacroblocks * fps;
        UINT32 level = eAVEncH264VLevel5_2;
        if (frameMacroblocks <= 8704 && macroblocksPerSecond <= 522240) level = eAVEncH264VLevel4_2;
        else if (frameMacroblocks <= 22080 && macroblocksPerSecond <= 589824) level = eAVEncH264VLevel5;
        else if (frameMacroblocks <= 36864 && macroblocksPerSecond <= 983040) level = eAVEncH264VLevel5_1;
        out->SetUINT32(MF_MT_MPEG2_LEVEL, level);
        out->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709);
        out->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709);
        out->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
        HRESULT hr = _mft->SetOutputType(0, out.Get(), 0);
        if (FAILED(hr)) { SetError(error, "The H.264 encoder rejected the output settings", hr); return false; }

        ComPtr<IMFMediaType> in;
        MFCreateMediaType(&in);
        in->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        in->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
        MFSetAttributeSize(in.Get(), MF_MT_FRAME_SIZE, width, height);
        MFSetAttributeRatio(in.Get(), MF_MT_FRAME_RATE, fps, 1);
        MFSetAttributeRatio(in.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
        in->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        in->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709);
        in->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709);
        in->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
        in->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
        hr = _mft->SetInputType(0, in.Get(), 0);
        if (FAILED(hr)) { SetError(error, "The H.264 encoder rejected the picture format", hr); return false; }

        MFT_OUTPUT_STREAM_INFO info{};
        if (SUCCEEDED(_mft->GetOutputStreamInfo(0, &info))) {
            _outputBytes = info.cbSize;
            _providesSamples = (info.dwFlags & (MFT_OUTPUT_STREAM_PROVIDES_SAMPLES | MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES)) != 0;
        }
        _mft->ProcessMessage(MFT_MESSAGE_COMMAND_FLUSH, 0);
        _mft->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
        _mft->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
        return true;
    }

    MfSession _mf;
    ComPtr<IMFTransform> _mft;
    ComPtr<ICodecAPI> _api;
    ComPtr<IMFMediaEventGenerator> _events;   // set for an asynchronous (hardware) encoder
    int _needInput = 0;
    int _dropped = 0;
    ComPtr<IMFSample> _pending;   // a picture waiting for the asynchronous encoder to ask for input
    int _width = 0, _height = 0, _fps = 30;
    std::int64_t _frameHns = 333333;
    DWORD _outputBytes = 0;
    bool _providesSamples = false;
    bool _hardware = false;
    std::string _name;
};

class MfAacEncoder final : public AacEncoder {
public:
    bool Init(int kbps, std::string* error) {
        if (!_mf.ok) { SetError(error, "Could not start Media Foundation", E_FAIL); return false; }
        _mft = FindEncoder(MFT_CATEGORY_AUDIO_ENCODER, MFMediaType_Audio, MFAudioFormat_AAC);
        if (!_mft) { SetError(error, "Windows has no AAC encoder available", MF_E_TOPO_CODEC_NOT_FOUND); return false; }
        const int bytesPerSecond = std::clamp(kbps, 96, 192) * 1000 / 8;
        ComPtr<IMFMediaType> out;
        MFCreateMediaType(&out);
        out->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        out->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC);
        out->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        out->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000);
        out->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
        out->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, bytesPerSecond);
        out->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 1);
        out->SetUINT32(MF_MT_AAC_PAYLOAD_TYPE, 0);   // raw AAC frames, no ADTS
        out->SetUINT32(MF_MT_AAC_AUDIO_PROFILE_LEVEL_INDICATION, 0x29);
        HRESULT hr = _mft->SetOutputType(0, out.Get(), 0);
        if (FAILED(hr)) { SetError(error, "The AAC encoder rejected the output settings", hr); return false; }
        ComPtr<IMFMediaType> in;
        MFCreateMediaType(&in);
        in->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
        in->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM);
        in->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        in->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000);
        in->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
        in->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
        in->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 48000 * 4);
        hr = _mft->SetInputType(0, in.Get(), 0);
        if (FAILED(hr)) { SetError(error, "The AAC encoder rejected the audio format", hr); return false; }
        MFT_OUTPUT_STREAM_INFO info{};
        if (SUCCEEDED(_mft->GetOutputStreamInfo(0, &info))) {
            _outputBytes = info.cbSize;
            _providesSamples = (info.dwFlags & (MFT_OUTPUT_STREAM_PROVIDES_SAMPLES | MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES)) != 0;
        }
        _mft->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
        _mft->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
        return true;
    }

    std::vector<std::vector<std::uint8_t>> Encode(const std::int16_t* stereoFrames, size_t frameCount) override {
        std::vector<std::vector<std::uint8_t>> frames;
        if (frameCount == 0) return frames;
        const DWORD bytes = static_cast<DWORD>(frameCount * 4);
        const std::int64_t duration = static_cast<std::int64_t>(frameCount) * 10000000LL / 48000;
        ComPtr<IMFSample> sample = MakeSample(stereoFrames, bytes, _timeHns, duration);
        if (!sample) return frames;
        _timeHns += duration;
        auto collect = [&](const BYTE* d, DWORD n, std::int64_t, bool) { frames.emplace_back(d, d + n); };
        HRESULT hr = _mft->ProcessInput(0, sample.Get(), 0);
        if (hr == MF_E_NOTACCEPTING) {
            DrainOutput(_mft.Get(), _outputBytes, _providesSamples, collect);
            hr = _mft->ProcessInput(0, sample.Get(), 0);
        }
        if (FAILED(hr)) return frames;
        DrainOutput(_mft.Get(), _outputBytes, _providesSamples, collect);
        return frames;
    }

private:
    MfSession _mf;
    ComPtr<IMFTransform> _mft;
    DWORD _outputBytes = 0;
    bool _providesSamples = false;
    std::int64_t _timeHns = 0;
};

} // namespace

std::unique_ptr<H264Encoder> H264Encoder::Create(int width, int height, int fps, int kbps, int keyframeSeconds, std::string* error, bool preferHardware) {
    auto encoder = std::make_unique<MfH264Encoder>();
    if (!encoder->Init(width, height, fps, kbps, keyframeSeconds, preferHardware, error)) return nullptr;
    return encoder;
}

std::unique_ptr<AacEncoder> AacEncoder::Create(int kbps, std::string* error) {
    auto encoder = std::make_unique<MfAacEncoder>();
    if (!encoder->Init(kbps, error)) return nullptr;
    return encoder;
}

} // namespace hl2::gui
