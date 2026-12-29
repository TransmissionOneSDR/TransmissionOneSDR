#pragma once

// The look of DAB Radio (user, 2026-12-24: "nicer to look at rather than just a list", then "add all 3" of the other designs, with the
// right-click menu and a HUD). DabBoard draws the stations and what is playing in one of four looks; the same board is used in the window
// and on a HUD. It takes what it shows from DabLink, which the main window fills in.

#include <array>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

#include <QImage>
#include <QString>
#include <QStringList>
#include <QWidget>

class QMenu;

namespace hl2::gui {

/// Up to two letters that stand for a station ("BBC Radio 4" -> "R4", "Cool FM" -> "CF").
[[nodiscard]] QString DabInitials(const QString& name);
/// The same colour for the same station every time.
[[nodiscard]] QColor DabColour(const QString& name);
/// The programme type a station declares, in words; empty for none or an unknown number.
[[nodiscard]] QString DabGenre(int programType);

/// What is playing. A number below zero (or zero for bitRate) means "not known" and is left out.
struct DabNowPlaying {
    QString station;
    QString genre;
    QString ensemble;
    QString channel;          // "Channel 12D  (229.072 MHz)"
    bool dabPlus = false;
    int bitRate = 0;
    bool stereo = false;
    int sampleRate = 0;
    QString text;             // the programme text the station sends
    QStringList earlier;      // texts before this one, newest first
    QImage picture;           // the slideshow picture, if the station sends one
    int snrDb = -1;
    int signalData = -1;      // percent of the multiplex's information received intact
    int audioFrames = -1;     // percent of this station's audio received intact
    bool playing = false;
};

struct DabStation {
    int id = 0;               // what DabLink::choose takes
    QString name;
    QString channel;          // "12D"
    bool playing = false;
};

struct DabBoardData {
    DabNowPlaying now;
    std::vector<DabStation> stations;
    std::vector<std::pair<QString, double>> channels;   // every channel's name and MHz, for the tuner's dial
    int channelIndex = 0;
    std::vector<float> levels;                          // recent loudness, oldest first, 0..1
    bool running = false;
    QString status;
};

/// Where the board gets what it shows, and what its clicks do.
struct DabLink {
    std::function<DabBoardData()> data;
    std::function<void(int id)> choose;
    std::function<void()> startStop;
    std::function<void()> openWindow;
    std::function<void(const std::array<int, 10>& db)> eqChanged;
    std::function<std::vector<double>()> bandLevels;
};
[[nodiscard]] DabLink& DabBoardLink();

/// The four looks, in the order the menu lists them.
[[nodiscard]] QStringList DabLookNames();
[[nodiscard]] int DabLook();
void SetDabLook(int look);
/// Adds a tickable line for each look.
void AddDabLookActions(QMenu& menu);

class DabBoard : public QWidget {
public:
    explicit DabBoard(QWidget* parent = nullptr);
    /// Fixed contents, for tests; on screen the board asks DabLink a few times a second.
    void Show(const DabBoardData& data);
    [[nodiscard]] QSize sizeHint() const override { return {900, 640}; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    void Refresh();
    [[nodiscard]] QRectF Canvas() const;
    DabBoardData _data;
    std::vector<std::pair<QRectF, int>> _hits;   // canvas rectangles of the stations drawn
    int _first = 0;
    int _perRow = 1;
    int _perPage = 12;
};

} // namespace hl2::gui
