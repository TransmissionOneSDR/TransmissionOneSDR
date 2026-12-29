#pragma once

namespace hl2::gui {

// Which native graphics API QRhi-based widgets should target. A single,
// whole-window, restart-required choice - not a per-widget runtime toggle -
// because a QRhiWidget configured for Direct3D11 cannot coexist in the same
// top-level window as any QOpenGLWidget (Qt commits one compositor backend
// per window; see a project note
// 20260903 memory for the full investigation). MainWindow reads this once,
// before BuildUi() constructs anything, and either skips constructing the
// raw-OpenGL renderers entirely (Direct3D11) or builds them as before
// (OpenGL, the default).
enum class GpuRendererBackend {
    OpenGL,
    Direct3D11,
};

} // namespace hl2::gui
