#include "app_window_capture.hpp"

#include <algorithm>
#include <cstring>

#include <QPainter>
#include <QRegion>
#include <QWidget>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <dwmapi.h>

#ifndef PW_RENDERFULLCONTENT
#define PW_RENDERFULLCONTENT 0x00000002
#endif

namespace hl2::gui {

namespace {

struct Found {
    HWND hwnd;
    RECT rect;
    bool layered;
};

struct EnumState {
    std::vector<Found>* windows;
    const std::vector<HWND>* excluded;
};

// A window is private when it is one of the excluded windows or is owned by one (a dialog, message box or popup opened from Settings).
bool IsExcludedOrOwned(HWND hwnd, const std::vector<HWND>& excluded) {
    for (HWND w = hwnd; w; w = GetWindow(w, GW_OWNER)) {
        if (std::find(excluded.begin(), excluded.end(), w) != excluded.end()) return true;
    }
    return false;
}

// The visible rectangle of a window without the invisible resize border Windows 10/11 adds.
RECT VisibleRect(HWND hwnd) {
    RECT r{};
    if (FAILED(DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof(r)))) GetWindowRect(hwnd, &r);
    return r;
}

struct AllWindow {
    RECT rect;
    bool shown;   // true: this program's window that may be streamed
};

struct AllState {
    std::vector<AllWindow>* windows;
    const std::vector<HWND>* excluded;
};

// Every visible top-level window on the screen, top of the z-order first.
BOOL CALLBACK EnumAllProc(HWND hwnd, LPARAM lParam) {
    auto* state = reinterpret_cast<AllState*>(lParam);
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) return TRUE;
    BOOL cloaked = FALSE;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    const bool ours = pid == GetCurrentProcessId() && !IsExcludedOrOwned(hwnd, *state->excluded);
    if (!ours) {
        // A click-through see-through overlay of another program (a game overlay, a screen recorder's frame) covers things without hiding them:
        // treating it as solid would black out the whole picture.
        const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
        if ((style & WS_EX_LAYERED) && (style & WS_EX_TRANSPARENT) && pid != GetCurrentProcessId()) return TRUE;
    }
    state->windows->push_back({VisibleRect(hwnd), ours});
    return TRUE;
}

BOOL CALLBACK EnumProc(HWND hwnd, LPARAM lParam) {
    auto* state = reinterpret_cast<EnumState*>(lParam);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != GetCurrentProcessId()) return TRUE;
    if (!IsWindowVisible(hwnd) || IsIconic(hwnd)) return TRUE;
    if (IsExcludedOrOwned(hwnd, *state->excluded)) return TRUE;
    BOOL cloaked = FALSE;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked) return TRUE;
    RECT rect{};
    if (!GetWindowRect(hwnd, &rect)) return TRUE;
    if (rect.right - rect.left < 8 || rect.bottom - rect.top < 8) return TRUE;
    const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    state->windows->push_back({hwnd, rect, (exStyle & WS_EX_LAYERED) != 0});
    return TRUE;
}

} // namespace

AppWindowCapture::~AppWindowCapture() {
    if (_fastDc) {
        SelectObject(static_cast<HDC>(_fastDc), static_cast<HGDIOBJ>(_fastOld));
        DeleteDC(static_cast<HDC>(_fastDc));
    }
    if (_fastDib) DeleteObject(static_cast<HBITMAP>(_fastDib));
}

void AppWindowCapture::SetExcluded(const std::vector<const QWidget*>& widgets) {
    std::vector<std::uintptr_t> handles;
    for (const QWidget* w : widgets) {
        if (w && w->isVisible()) handles.push_back(static_cast<std::uintptr_t>(w->winId()));
    }
    SetExcludedHandles(std::move(handles));
}

void AppWindowCapture::SetExcludedHandles(std::vector<std::uintptr_t> handles) {
    std::lock_guard lock(_mutex);
    _excludedHandles = std::move(handles);
}

QImage& AppWindowCapture::NextCanvas(int width, int height) {
    QImage& canvas = _ring[_ringNext];
    _ringNext = (_ringNext + 1) % 4;
    if (canvas.width() != width || canvas.height() != height || canvas.isNull()) canvas = QImage(width, height, QImage::Format_RGB32);
    return canvas;
}

QImage AppWindowCapture::Grab() {
    std::vector<HWND> excluded;
    {
        std::lock_guard lock(_mutex);
        for (std::uintptr_t h : _excludedHandles) {
            HWND hwnd = reinterpret_cast<HWND>(h);
            if (IsWindowVisible(hwnd)) excluded.push_back(hwnd);
        }
    }
    std::vector<Found> windows;   // top of the z-order first
    EnumState state{&windows, &excluded};
    EnumWindows(EnumProc, reinterpret_cast<LPARAM>(&state));
    if (windows.empty()) return {};

    RECT bounds = windows.front().rect;
    for (const Found& f : windows) {
        bounds.left = std::min(bounds.left, f.rect.left);
        bounds.top = std::min(bounds.top, f.rect.top);
        bounds.right = std::max(bounds.right, f.rect.right);
        bounds.bottom = std::max(bounds.bottom, f.rect.bottom);
    }
    const int canvasW = std::min<int>(bounds.right - bounds.left, 7680);
    const int canvasH = std::min<int>(bounds.bottom - bounds.top, 4320);
    QImage canvas = NextCanvas(canvasW, canvasH);   // shares the ring entry; the fill below detaches only if the encoder still holds the old picture
    HDC screen = GetDC(nullptr);

    if (_method == CaptureMethod::Fast) {
        // One copy of the screen area the windows cover, into a bitmap that is kept between pictures (re-made only when the size changes).
        if (!_fastDib || _fastWidth != canvasW || _fastHeight != canvasH) {
            if (_fastDc) {
                SelectObject(static_cast<HDC>(_fastDc), static_cast<HGDIOBJ>(_fastOld));
                DeleteDC(static_cast<HDC>(_fastDc));
                _fastDc = nullptr;
            }
            if (_fastDib) DeleteObject(static_cast<HBITMAP>(_fastDib));
            BITMAPINFO fast{};
            fast.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            fast.bmiHeader.biWidth = canvasW;
            fast.bmiHeader.biHeight = -canvasH;
            fast.bmiHeader.biPlanes = 1;
            fast.bmiHeader.biBitCount = 32;
            fast.bmiHeader.biCompression = BI_RGB;
            _fastBits = nullptr;
            _fastDib = CreateDIBSection(screen, &fast, DIB_RGB_COLORS, &_fastBits, nullptr, 0);
            _fastWidth = canvasW;
            _fastHeight = canvasH;
            if (_fastDib && _fastBits) {
                _fastDc = CreateCompatibleDC(screen);
                _fastOld = SelectObject(static_cast<HDC>(_fastDc), static_cast<HBITMAP>(_fastDib));
            }
        }
        if (_fastDc && _fastBits) {
            BitBlt(static_cast<HDC>(_fastDc), 0, 0, canvasW, canvasH, screen, bounds.left, bounds.top, SRCCOPY | CAPTUREBLT);
            if (canvas.bytesPerLine() == canvasW * 4) std::memcpy(canvas.bits(), _fastBits, static_cast<size_t>(canvasW) * canvasH * 4);
            else for (int y = 0; y < canvasH; ++y) std::memcpy(canvas.scanLine(y), static_cast<const std::uint8_t*>(_fastBits) + static_cast<size_t>(y) * canvasW * 4, static_cast<size_t>(canvasW) * 4);
            // The screen copy holds whatever is on screen there. Walk every window top to bottom and keep only the parts where one of this
            // program's streamable windows is the topmost thing; everything else (other programs, the desktop between the windows, the excluded
            // windows and their dialogs) is painted black.
            std::vector<AllWindow> all;
            AllState allState{&all, &excluded};
            EnumWindows(EnumAllProc, reinterpret_cast<LPARAM>(&allState));
            QRegion taken, keep;
            for (const AllWindow& w : all) {
                const QRegion rect(QRect(w.rect.left - bounds.left, w.rect.top - bounds.top, w.rect.right - w.rect.left, w.rect.bottom - w.rect.top));
                if (w.shown) keep += rect.subtracted(taken);
                taken += rect;
            }
            QPainter blackout(&canvas);
            for (const QRect& r : QRegion(QRect(0, 0, canvasW, canvasH)).subtracted(keep)) blackout.fillRect(r, Qt::black);
        }
        ReleaseDC(nullptr, screen);
        return canvas;
    }

    canvas.fill(Qt::black);
    QPainter painter(&canvas);
    for (auto it = windows.rbegin(); it != windows.rend(); ++it) {   // bottom of the z-order first, so the top windows end up on top
        const int w = it->rect.right - it->rect.left;
        const int h = it->rect.bottom - it->rect.top;
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h;   // top-down
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HBITMAP dib = CreateDIBSection(screen, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!dib || !bits) continue;
        HDC memory = CreateCompatibleDC(screen);
        HGDIOBJ old = SelectObject(memory, dib);
        std::memset(bits, 0, static_cast<size_t>(w) * h * 4);
        const BOOL ok = PrintWindow(it->hwnd, memory, PW_RENDERFULLCONTENT);
        if (ok) {
            // A see-through (layered) window keeps its per-pixel alpha; if that alpha is all zero the window did not report any, so it is
            // drawn opaque instead of vanishing. Ordinary windows are always opaque (GDI leaves their alpha at zero).
            bool useAlpha = false;
            if (it->layered) {
                const auto* px = static_cast<const std::uint32_t*>(bits);
                for (size_t i = 0; i < static_cast<size_t>(w) * h; i += 7) {
                    if ((px[i] >> 24) != 0) { useAlpha = true; break; }
                }
            }
            const QImage image(static_cast<const uchar*>(bits), w, h, w * 4,
                               useAlpha ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
            painter.drawImage(it->rect.left - bounds.left, it->rect.top - bounds.top, image);
        }
        SelectObject(memory, old);
        DeleteDC(memory);
        DeleteObject(dib);
    }
    ReleaseDC(nullptr, screen);
    painter.end();
    return canvas;
}

} // namespace hl2::gui
