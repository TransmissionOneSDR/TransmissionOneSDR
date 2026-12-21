#pragma once

// The digital decodes in three layouts (8 December 2026), for the Digital Decodes window and HUD: a highlighted list, the stations worth
// answering first, and one card per station. "Classic" is not drawn here: it is the table as it was.

#include <functional>
#include <vector>

#include <QString>
#include <QWidget>

class QMenu;

namespace hl2::gui {

enum class DecodeLook { Classic = 0, Highlighted = 1, Important = 2, Cards = 3 };

struct DecodeEntry {
    qint64 epochSeconds = 0;
    QString time;      // "21:42:15"
    QString mode;
    int snrDb = 0;
    double freqHz = 0.0;   // where it was heard (dial + audio tone), 0 if unknown
    QString message;
    QString call;      // the sending station, empty if unknown
    QString country;
    bool toMe = false;
    bool cq = false;
    bool newCountry = false;   // not in the logbook on this band
    bool worked = false;       // this call is already in the logbook on this band
};

/// Whether a message is a CQ, and whether it is addressed to `myCall` (its first word, as FT8 and FT4 write it).
void ClassifyDecode(const QString& message, const QString& myCall, bool& cq, bool& toMe);
/// The latest message of each station heard in the two minutes up to the newest decode: calling me first, then new countries, then CQs.
[[nodiscard]] std::vector<DecodeEntry> RecentStations(const std::vector<DecodeEntry>& entries);

[[nodiscard]] DecodeLook SavedDecodeLook();
/// The "Decode layout" submenu. `changed` runs after a different layout has been saved.
void AddDecodeLookMenu(QMenu& menu, std::function<void()> changed);
void SetDecodeLookHandler(std::function<void()> handler);
/// Where the boards read the decodes from, oldest first.
void SetDecodeBoardSource(std::function<std::vector<DecodeEntry>()> source);

/// `scrollRows` counts back from the newest (highlighted list only).
void PaintDecodeBoard(QPainter& painter, const QSize& size, DecodeLook look, const std::vector<DecodeEntry>& entries, int scrollRows);

class DecodeBoard : public QWidget {
public:
    explicit DecodeBoard(QWidget* parent = nullptr);

protected:
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    void Fetch();
    std::vector<DecodeEntry> _entries;
    int _scrollRows = 0;
};

} // namespace hl2::gui
