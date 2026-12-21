#include "plugin_manager.hpp"

#include <QAction>
#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QLibrary>
#include <QMenu>
#include <QWidget>

#if defined(_WIN32)
#include <Windows.h>
#endif

namespace hl2::gui {

namespace {
using CreateReceiverPluginFn = hl2::plugin_api::IReceiverPlugin* (*)();
}

PluginManager::PluginManager(QWidget* hostParent, QObject* parent)
    : QObject(parent), _hostParent(hostParent) {}

PluginManager::~PluginManager() = default;

void PluginManager::LoadPluginsInto(QMenu* menu) {
    // <exe dir>/plugins - deliberately NOT QStandardPaths::AppDataLocation
    // or similar (those move with the OS/user, plugins ship as files
    // sitting next to the exe, same as every other runtime DLL this app's
    // own CMakeLists already copies there - see app/hl2_gui/CMakeLists.txt's
    // WDSP_RUNTIME_DLLS-style copy steps for the established convention).
    QDir pluginsDir(QCoreApplication::applicationDirPath() + "/plugins");
    if (!pluginsDir.exists()) return; // no plugins folder at all - nothing to do, app is unchanged

#if defined(_WIN32)
    // Real bug found+fixed 2026-09-14 (SDRplay plugin integration testing):
    // a plugin's OWN private dependencies (e.g. a vendor SDK DLL) sitting
    // only in this plugins/ subfolder are NOT found by Windows' default
    // DLL search order when THIS app (living one directory up) is what
    // calls LoadLibrary - that order searches the app's own directory,
    // System32, Windows dir, and PATH, but never "the directory containing
    // the DLL being loaded" unless it coincides with one of those.
    // SetDllDirectory adds this folder as an extra search location for the
    // whole process. Confirmed via a real crash-diagnosis session: this
    // alone was NOT the only real issue found - see the loop's own remarks
    // below for the other (a plugin must never ship its own copies of
    // Qt/anything this host app already provides, or two independent Qt
    // runtimes end up loaded in one process, a real, reliably-crashing
    // situation, confirmed via Windows Event Viewer showing a fault
    // straight inside Qt6Widgets.dll).
    SetDllDirectoryW(reinterpret_cast<const wchar_t*>(pluginsDir.absolutePath().utf16()));
#endif

    const auto dllFiles = pluginsDir.entryList({"*.dll"}, QDir::Files);
    for (const QString& fileName : dllFiles) {
        const QString fullPath = pluginsDir.absoluteFilePath(fileName);

        auto library = std::make_unique<QLibrary>(fullPath);
        if (!library->load()) {
            qWarning() << "PluginManager: failed to load" << fullPath << "-" << library->errorString();
            continue;
        }

        auto* createFn = reinterpret_cast<CreateReceiverPluginFn>(library->resolve("CreateReceiverPlugin"));
        if (!createFn) {
            qWarning() << "PluginManager:" << fullPath << "does not export CreateReceiverPlugin - skipping";
            library->unload();
            continue;
        }

        hl2::plugin_api::IReceiverPlugin* plugin = createFn();
        if (!plugin) {
            qWarning() << "PluginManager:" << fullPath << "CreateReceiverPlugin() returned null - skipping";
            library->unload();
            continue;
        }

        _plugins.push_back(LoadedPlugin{std::move(library), plugin, nullptr});
        LoadedPlugin* entry = &_plugins.back();

        // Same lazy-construct-on-first-show idiom as MainWindow's own
        // ShowXWindow() methods (e.g. ShowAntennaAnalyzerWindow) - the
        // plugin's window is a real, possibly heavy receiver (its own DSP
        // engine/audio/spectrum), not constructed until the user actually
        // asks for it.
        auto* action = menu->addAction(plugin->Name());
        connect(action, &QAction::triggered, this, [this, entry] {
            if (!entry->window) entry->window = entry->plugin->CreateReceiverWindow(_hostParent);
            entry->window->show();
            entry->window->raise();
            entry->window->activateWindow();
        });
    }
}

} // namespace hl2::gui
