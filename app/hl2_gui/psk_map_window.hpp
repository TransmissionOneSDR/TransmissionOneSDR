#pragma once

#include <QUrl>
#include <QWidget>

class QCloseEvent;
class QLabel;
class QLineEdit;
class QPushButton;
class QShowEvent;
#ifdef HL2_ENABLE_LIVE_MAP
class QWebEngineView;
#endif

namespace hl2::gui {

/// View > PSK Reporter Map: PSK Reporter's own live map (https://pskreporter.info/pskmap.html) in a window of the program, so the stations that are hearing you
/// (and the ones you hear) can be watched without a browser. It is the web page itself, not our own copy of the data, so it shows exactly what the site shows,
/// follows the site's own rules and costs the program nothing; it is only loaded when the window is first shown. The callsign box passes your call to the page.
class PskMapWindow : public QWidget {
    Q_OBJECT
public:
    explicit PskMapWindow(QWidget* parent = nullptr);

    /// The map page for a callsign (empty = no callsign).
    [[nodiscard]] static QUrl MapUrl(const QString& call);
    /// The script that gives the loaded page the application's colours (also used by the HUD's own view of the page).
    [[nodiscard]] static QString ColourScript();

    /// Re-colours the page with the application's colours (also done every time the page finishes loading, and by MainWindow when the accent changes).
    void RefreshColours();

protected:
    void showEvent(QShowEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    void Load();

    QLineEdit* _callEdit = nullptr;
    QPushButton* _showButton = nullptr;
    QPushButton* _browserButton = nullptr;
    QLabel* _status = nullptr;
    bool _loaded = false;
#ifdef HL2_ENABLE_LIVE_MAP
    QWebEngineView* _view = nullptr;
#else
    QLabel* _unavailable = nullptr;
#endif
};

} // namespace hl2::gui
