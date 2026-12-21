#pragma once

// Deliberately the ONLY thing this app shares with any optional receiver
// plugin (e.g. the separate SDRplay plugin project) - a small, stable,
// generic contract with zero knowledge of any specific hardware. A plugin
// is just a DLL that exports CreateReceiverPlugin() and returns an object
// implementing this interface; PluginManager (plugin_manager.hpp, app/
// hl2_gui) is the only code in this app that touches it. Nothing else in
// this app (MainWindow's HL2 session/connect code, ReceiverPanel, RxChannel
// usage elsewhere) knows or cares that this header exists.
//
// Binary compatibility note: a plugin DLL must be built against the SAME
// Qt6 version/vcpkg baseline and MSVC toolset/CRT linkage as this app
// (confirmed safe here because this project links Qt6 dynamically - see
// CMakePresets.json's x64-windows triplet and app/hl2_gui/CMakeLists.txt's
// own Qt6 runtime-DLL copy step) - a mismatched Qt build on either side of
// this boundary would risk real ABI breakage passing a QWidget* across it.

#include <QString>

class QWidget;

namespace hl2::plugin_api {

class IReceiverPlugin {
public:
    virtual ~IReceiverPlugin() = default;

    /// Shown as the plugin's own View-menu entry text, e.g. "SDRplay RSP1A".
    virtual QString Name() const = 0;

    /// Returns a fully self-contained receiver window (its own connect
    /// lifecycle, DSP engine, audio output, spectrum/waterfall, settings -
    /// nothing borrowed from `parent`). Called once, lazily, the first time
    /// the user opens this plugin's View-menu entry; PluginManager owns the
    /// returned widget from then on (same "construct on first show" pattern
    /// this app's own floating windows already use).
    virtual QWidget* CreateReceiverWindow(QWidget* parent) = 0;
};

} // namespace hl2::plugin_api

// Every plugin DLL exports exactly this one C function - a plain C linkage
// factory avoids C++ name-mangling differences between compilers/compiler
// versions being a second, independent way for a mismatched plugin build to
// fail (on top of the Qt-ABI constraint noted above, which this alone does
// NOT protect against).
extern "C" {
#if defined(_WIN32)
#define HL2_PLUGIN_EXPORT __declspec(dllexport)
#else
#define HL2_PLUGIN_EXPORT
#endif
HL2_PLUGIN_EXPORT hl2::plugin_api::IReceiverPlugin* CreateReceiverPlugin();
}
