#pragma once

#include <cstdint>
#include <mutex>
#include <vector>

#include <QImage>

class QWidget;

// Picture of the whole application for the live stream: every visible top-level window that belongs to this program, drawn into one
// canvas at the places they have on the screen (so the picture is the program's layout, minus the desktop and every other program).
// Grab() may run on any one thread (the Fast method is meant for the streaming worker thread, so it costs the display nothing); the Exact
// method must run on the GUI thread, because Windows asks the window's own thread to paint it.
namespace hl2::gui {

enum class CaptureMethod {
    /// Each window is read through DWM (PrintWindow with the full-content flag), so a window that another program covers, or that is partly
    /// off screen, is still captured whole, and nothing of any other program can end up in the picture. Costs more per picture.
    Exact,
    /// One copy of the screen area the windows cover. Much cheaper; everything that is not one of this program's own streamable windows on top
    /// (other programs, the desktop between the windows, the excluded windows and their dialogs) is painted black afterwards.
    Fast,
};

class AppWindowCapture {
public:
    AppWindowCapture() = default;
    ~AppWindowCapture();
    AppWindowCapture(const AppWindowCapture&) = delete;
    AppWindowCapture& operator=(const AppWindowCapture&) = delete;
    void SetMethod(CaptureMethod method) { _method = method; }
    /// Windows whose widgets are listed here are left out of the picture (the Go Live window with its stream key, for instance).
    /// GUI thread: the widgets' window handles are looked up here, so Grab() never touches a widget.
    void SetExcluded(const std::vector<const QWidget*>& widgets);
    /// Any thread.
    void SetExcludedHandles(std::vector<std::uintptr_t> handles);

    /// The composite, or a null image when the program has no visible window. The canvas covers the bounding box of the windows.
    [[nodiscard]] QImage Grab();

private:
    QImage& NextCanvas(int width, int height);

    std::mutex _mutex;
    std::vector<std::uintptr_t> _excludedHandles;   // HWNDs, guarded by _mutex
    CaptureMethod _method = CaptureMethod::Exact;
    QImage _ring[4];   // canvases are reused instead of allocated for every picture (the encoder may still hold the last few)
    int _ringNext = 0;
    // The Fast method copies the screen into one reused bitmap instead of creating a new one for every picture.
    void* _fastDib = nullptr;    // HBITMAP
    void* _fastDc = nullptr;     // HDC with the bitmap selected
    void* _fastOld = nullptr;    // the bitmap that was selected before
    void* _fastBits = nullptr;
    int _fastWidth = 0, _fastHeight = 0;
};

} // namespace hl2::gui
