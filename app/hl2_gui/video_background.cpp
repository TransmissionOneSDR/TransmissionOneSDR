#include "video_background.hpp"

#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <chrono>
#include <cstdlib>
#include <map>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <propvarutil.h>
#include <wrl/client.h>

namespace hl2::gui {

using Microsoft::WRL::ComPtr;

namespace {

// One decoder per file, shared by whoever shows it.
QMutex g_registryMutex;
std::map<QString, std::weak_ptr<VideoBackground>>& Registry() {
    static std::map<QString, std::weak_ptr<VideoBackground>> registry;
    return registry;
}

// Opens `path` and asks for plain RGB32 frames from its first video stream. Returns false if Media Foundation cannot do that.
bool OpenReader(const QString& path, ComPtr<IMFSourceReader>& reader, UINT32& width, UINT32& height, LONG& stride) {
    ComPtr<IMFAttributes> attributes;
    if (FAILED(MFCreateAttributes(&attributes, 1))) return false;
    attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);   // lets the reader convert whatever the file holds to RGB32
    if (FAILED(MFCreateSourceReaderFromURL(reinterpret_cast<LPCWSTR>(path.utf16()), attributes.Get(), &reader))) return false;
    reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
    if (FAILED(reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), TRUE))) return false;

    ComPtr<IMFMediaType> wanted;
    if (FAILED(MFCreateMediaType(&wanted))) return false;
    wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    wanted->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    if (FAILED(reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, wanted.Get()))) return false;

    ComPtr<IMFMediaType> actual;
    if (FAILED(reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &actual))) return false;
    if (FAILED(MFGetAttributeSize(actual.Get(), MF_MT_FRAME_SIZE, &width, &height)) || width == 0 || height == 0) return false;
    // The stride is negative for a bottom-up picture (the usual case for RGB); missing means a plain top-down one.
    stride = static_cast<LONG>(MFGetAttributeUINT32(actual.Get(), MF_MT_DEFAULT_STRIDE, static_cast<UINT32>(width * 4)));
    if (stride == 0) stride = static_cast<LONG>(width * 4);
    return true;
}

} // namespace

bool VideoBackground::IsVideoFile(const QString& path) {
    const QString suffix = QFileInfo(path).suffix().toLower();
    return suffix == "mp4" || suffix == "m4v" || suffix == "mov" || suffix == "wmv" || suffix == "avi";
}

bool VideoBackground::CanOpen(const QString& path) {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool comOwned = SUCCEEDED(com);   // S_FALSE (already initialised on this thread) also needs the matching CoUninitialize
    bool ok = false;
    if (SUCCEEDED(MFStartup(MF_VERSION))) {
        ComPtr<IMFSourceReader> reader;
        UINT32 w = 0, h = 0;
        LONG stride = 0;
        ok = OpenReader(path, reader, w, h, stride);
        reader.Reset();
        MFShutdown();
    }
    if (comOwned) CoUninitialize();
    return ok;
}

std::shared_ptr<VideoBackground> VideoBackground::Acquire(const QString& path) {
    QMutexLocker lock(&g_registryMutex);
    auto& registry = Registry();
    if (auto it = registry.find(path); it != registry.end()) {
        if (auto existing = it->second.lock()) return existing;
    }
    std::shared_ptr<VideoBackground> created(new VideoBackground(path));
    registry[path] = created;
    return created;
}

VideoBackground::VideoBackground(QString path) : _path(std::move(path)) {
    _thread = std::thread([this] { Run(); });
}

VideoBackground::~VideoBackground() {
    _stop.store(true);
    if (_thread.joinable()) _thread.join();
}

QImage VideoBackground::Frame() const {
    std::lock_guard lock(_mutex);
    return _frame;   // QImage is implicitly shared: the decoder replaces its frame, never edits one a caller still holds
}

void VideoBackground::Run() {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool comOwned = SUCCEEDED(com);
    if (FAILED(MFStartup(MF_VERSION))) {
        _failed.store(true);
        if (comOwned) CoUninitialize();
        return;
    }
    {
        ComPtr<IMFSourceReader> reader;
        UINT32 width = 0, height = 0;
        LONG stride = 0;
        if (!OpenReader(_path, reader, width, height, stride)) {
            _failed.store(true);
        } else {
            using Clock = std::chrono::steady_clock;
            Clock::time_point clockStart;
            LONGLONG firstStamp = 0;
            bool haveClock = false;
            int consecutiveFailures = 0;

            while (!_stop.load()) {
                DWORD flags = 0;
                LONGLONG stamp = 0;
                ComPtr<IMFSample> sample;
                const HRESULT hr = reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, nullptr, &flags, &stamp, &sample);
                if (FAILED(hr) || (flags & MF_SOURCE_READERF_ERROR)) {
                    if (++consecutiveFailures > 5) { _failed.store(true); break; }
                    continue;
                }
                consecutiveFailures = 0;
                if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {   // end of the clip: back to the start, and the clock starts again
                    PROPVARIANT start;
                    PropVariantInit(&start);
                    start.vt = VT_I8;
                    start.hVal.QuadPart = 0;
                    reader->SetCurrentPosition(GUID_NULL, start);
                    PropVariantClear(&start);
                    haveClock = false;
                    continue;
                }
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

                // Show each frame at its own time: wait until (time since the clip started) reaches the frame's timestamp.
                if (!haveClock) { clockStart = Clock::now(); firstStamp = stamp; haveClock = true; }
                const auto due = clockStart + std::chrono::nanoseconds((stamp - firstStamp) * 100);   // timestamps are in 100 ns units
                while (!_stop.load() && Clock::now() < due) {
                    const auto left = due - Clock::now();
                    std::this_thread::sleep_for(std::min<Clock::duration>(left, std::chrono::milliseconds(20)));
                }
                if (_stop.load()) break;

                ComPtr<IMFMediaBuffer> buffer;
                if (FAILED(sample->ConvertToContiguousBuffer(&buffer))) continue;
                BYTE* data = nullptr;
                DWORD length = 0;
                if (FAILED(buffer->Lock(&data, nullptr, &length))) continue;
                const int bytesPerLine = std::abs(static_cast<int>(stride));
                QImage frame;
                if (static_cast<qint64>(bytesPerLine) * static_cast<qint64>(height) <= static_cast<qint64>(length)) {
                    // Wrap the memory, then copy it into an image of our own before the buffer is unlocked. A negative stride means the
                    // first row in memory is the bottom of the picture, so flip it.
                    const QImage wrapped(data, static_cast<int>(width), static_cast<int>(height), bytesPerLine, QImage::Format_RGB32);
                    frame = stride < 0 ? wrapped.flipped(Qt::Vertical) : wrapped.copy();
                }
                buffer->Unlock();
                if (frame.isNull()) continue;
                if (frame.width() > kMaxFrameWidth) frame = frame.scaledToWidth(kMaxFrameWidth, Qt::FastTransformation);
                // The fourth byte of an RGB32 frame from Media Foundation is not an alpha value (it can be 0), which made Qt's painter treat the
                // frame as transparent. Convert once here, on the decoder thread, to a format whose alpha is set to fully opaque.
                frame = frame.convertToFormat(QImage::Format_ARGB32_Premultiplied);

                {
                    std::lock_guard lock(_mutex);
                    _frame = std::move(frame);
                }
                _sequence.fetch_add(1, std::memory_order_relaxed);
            }
        }
    }
    MFShutdown();
    if (comOwned) CoUninitialize();
}

} // namespace hl2::gui
