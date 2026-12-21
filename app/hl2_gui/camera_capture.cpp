#include "camera_capture.hpp"

#include <cstdlib>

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

using Microsoft::WRL::ComPtr;

namespace {

QString AllocatedString(IMFActivate* activate, const GUID& key) {
    WCHAR* text = nullptr;
    UINT32 length = 0;
    QString result;
    if (SUCCEEDED(activate->GetAllocatedString(key, &text, &length)) && text) result = QString::fromWCharArray(text, static_cast<int>(length));
    CoTaskMemFree(text);
    return result;
}

// Enumerates the capture devices; calls `visit(activate, name, link)` for each and stops when it returns true.
template <typename Visit>
void ForEachCamera(Visit&& visit) {
    ComPtr<IMFAttributes> query;
    if (FAILED(MFCreateAttributes(&query, 1))) return;
    query->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE, MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
    IMFActivate** devices = nullptr;
    UINT32 count = 0;
    if (FAILED(MFEnumDeviceSources(query.Get(), &devices, &count))) return;
    bool done = false;
    for (UINT32 i = 0; i < count; ++i) {
        if (!done) {
            done = visit(devices[i], AllocatedString(devices[i], MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME),
                         AllocatedString(devices[i], MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK));
        }
        devices[i]->Release();
    }
    CoTaskMemFree(devices);
}

} // namespace

std::vector<CameraDevice> CameraCapture::ListDevices() {
    std::vector<CameraDevice> result;
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool comOwned = SUCCEEDED(com);
    if (SUCCEEDED(MFStartup(MF_VERSION))) {
        ForEachCamera([&](IMFActivate*, const QString& name, const QString& link) {
            if (!link.isEmpty()) result.push_back({name.isEmpty() ? QStringLiteral("Camera") : name, link});
            return false;
        });
        MFShutdown();
    }
    if (comOwned) CoUninitialize();
    return result;
}

CameraCapture::CameraCapture(QString symbolicLink) : _link(std::move(symbolicLink)) {
    _thread = std::thread([this] { Run(); });
}

CameraCapture::~CameraCapture() {
    _stop.store(true);
    if (_thread.joinable()) _thread.join();
}

QImage CameraCapture::Frame() const {
    std::lock_guard lock(_mutex);
    return _frame;   // implicitly shared: the worker replaces its frame, never edits one a caller still holds
}

void CameraCapture::Run() {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool comOwned = SUCCEEDED(com);
    if (FAILED(MFStartup(MF_VERSION))) {
        _failed.store(true);
        if (comOwned) CoUninitialize();
        return;
    }
    {
        ComPtr<IMFMediaSource> source;
        ForEachCamera([&](IMFActivate* activate, const QString&, const QString& link) {
            if (link != _link) return false;
            activate->ActivateObject(IID_PPV_ARGS(&source));
            return true;
        });

        ComPtr<IMFSourceReader> reader;
        UINT32 width = 0, height = 0;
        LONG stride = 0;
        bool opened = false;
        if (source) {
            ComPtr<IMFAttributes> attributes;
            if (SUCCEEDED(MFCreateAttributes(&attributes, 1))) {
                attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);   // converts the camera's MJPG / YUY2 / NV12 to RGB32
                if (SUCCEEDED(MFCreateSourceReaderFromMediaSource(source.Get(), attributes.Get(), &reader))) {
                    ComPtr<IMFMediaType> wanted;
                    ComPtr<IMFMediaType> actual;
                    if (SUCCEEDED(MFCreateMediaType(&wanted))) {
                        wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
                        wanted->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
                        opened = SUCCEEDED(reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, wanted.Get())) &&
                                 SUCCEEDED(reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &actual)) &&
                                 SUCCEEDED(MFGetAttributeSize(actual.Get(), MF_MT_FRAME_SIZE, &width, &height)) && width > 0 && height > 0;
                        if (opened) {
                            stride = static_cast<LONG>(MFGetAttributeUINT32(actual.Get(), MF_MT_DEFAULT_STRIDE, static_cast<UINT32>(width * 4)));
                            if (stride == 0) stride = static_cast<LONG>(width * 4);
                        }
                    }
                }
            }
        }
        if (!opened) {
            _failed.store(true);
        } else {
            int consecutiveFailures = 0;
            while (!_stop.load()) {
                DWORD flags = 0;
                LONGLONG stamp = 0;
                ComPtr<IMFSample> sample;
                const HRESULT hr = reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, nullptr, &flags, &stamp, &sample);
                if (FAILED(hr) || (flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_ENDOFSTREAM))) {
                    if (++consecutiveFailures > 5) { _failed.store(true); break; }   // unplugged or taken over by another program
                    Sleep(100);
                    continue;
                }
                consecutiveFailures = 0;
                if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
                    ComPtr<IMFMediaType> now;
                    if (SUCCEEDED(reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &now))) {
                        UINT32 w = 0, h = 0;
                        if (SUCCEEDED(MFGetAttributeSize(now.Get(), MF_MT_FRAME_SIZE, &w, &h)) && w && h) { width = w; height = h; }
                        const LONG s = static_cast<LONG>(MFGetAttributeUINT32(now.Get(), MF_MT_DEFAULT_STRIDE, static_cast<UINT32>(width * 4)));
                        stride = s != 0 ? s : static_cast<LONG>(width * 4);
                    }
                }
                if (!sample) continue;

                ComPtr<IMFMediaBuffer> buffer;
                if (FAILED(sample->ConvertToContiguousBuffer(&buffer))) continue;
                BYTE* data = nullptr;
                DWORD length = 0;
                if (FAILED(buffer->Lock(&data, nullptr, &length))) continue;
                const int bytesPerLine = std::abs(static_cast<int>(stride));
                QImage frame;
                if (static_cast<qint64>(bytesPerLine) * static_cast<qint64>(height) <= static_cast<qint64>(length)) {
                    // Copy before unlocking; a negative stride means the first row in memory is the bottom of the picture.
                    const QImage wrapped(data, static_cast<int>(width), static_cast<int>(height), bytesPerLine, QImage::Format_RGB32);
                    frame = stride < 0 ? wrapped.flipped(Qt::Vertical) : wrapped.copy();
                }
                buffer->Unlock();
                if (frame.isNull()) continue;
                if (frame.width() > kMaxFrameWidth) frame = frame.scaledToWidth(kMaxFrameWidth, Qt::FastTransformation);
                frame = frame.convertToFormat(QImage::Format_ARGB32_Premultiplied);   // the fourth byte of an MF RGB32 frame is not alpha

                {
                    std::lock_guard lock(_mutex);
                    _frame = std::move(frame);
                }
                _sequence.fetch_add(1, std::memory_order_relaxed);
            }
        }
        reader.Reset();
        if (source) source->Shutdown();   // releases the camera so its light goes off
    }
    MFShutdown();
    if (comOwned) CoUninitialize();
}

} // namespace hl2::gui
