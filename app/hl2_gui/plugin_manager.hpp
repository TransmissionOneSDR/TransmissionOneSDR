#pragma once

#include <memory>
#include <vector>

#include <QObject>

#include "hl2/plugin_api/ireceiver_plugin.hpp"

class QMenu;
class QWidget;
class QLibrary;

namespace hl2::gui {

/// Discovers and loads optional receiver plugins (see include/hl2/
/// plugin_api/ireceiver_plugin.hpp's own remarks) from an "plugins"
/// subfolder next to the exe. Deliberately the ONLY code in this app that
/// knows plugins exist at all - MainWindow just asks it to add whatever it
/// finds into the View menu, same as every other floating window's own
/// View-menu entry (main_window.cpp's own viewMenu->addAction pattern).
/// With an empty/missing plugins folder this class does nothing at all -
/// the app's behavior is unchanged from before this class existed.
class PluginManager : public QObject {
    Q_OBJECT

public:
    explicit PluginManager(QWidget* hostParent, QObject* parent = nullptr);
    ~PluginManager() override;

    PluginManager(const PluginManager&) = delete;
    PluginManager& operator=(const PluginManager&) = delete;

    /// Scans <exe dir>/plugins/*.dll for anything exporting
    /// CreateReceiverPlugin, and adds one QAction per plugin found into
    /// `menu` (its window is constructed lazily, on first click - same
    /// pattern MainWindow's own ShowXWindow() methods already use).
    void LoadPluginsInto(QMenu* menu);

private:
    struct LoadedPlugin {
        std::unique_ptr<QLibrary> library; // kept loaded for the app's lifetime, never unloaded mid-session
        hl2::plugin_api::IReceiverPlugin* plugin = nullptr; // owned by the plugin DLL's own heap, not deleted from here
        QWidget* window = nullptr; // lazily created on first menu click
    };

    QWidget* _hostParent;
    std::vector<LoadedPlugin> _plugins;
};

} // namespace hl2::gui
