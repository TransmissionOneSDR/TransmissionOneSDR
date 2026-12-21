#pragma once

// Two drawn looks for any window that is a plain table (9 December 2026): a highlighted list and a grid of cards. The board reads the
// window's own QTableWidget, so the window keeps working the same: a click selects the row, a double-click does what a double-click on the
// table does (tune, for the skimmer, shortwave and FreeDV lists). "Classic" is the table as it was.

#include <functional>
#include <vector>

#include <QString>
#include <QElapsedTimer>
#include <QHash>
#include <QSet>
#include <QWidget>

class QLayout;
class QMenu;
class QTableWidget;

namespace hl2::gui {

struct TableLookSpec {
    QString settingsKey;                 // e.g. "txLogWindow/look"
    int title = 0;                       // the big text
    std::vector<int> subtitle;           // dimmer text under it, joined with " - "
    std::vector<int> details;            // shown as "Header value"
    int meter = -1;                      // a numeric column drawn as a bar, -1 = none
    double meterMin = 0.0;
    double meterMax = 0.0;               // 0 = the largest value in the column
    bool meterHighIsGood = true;         // false: a high value turns the bar amber and red (SWR)
    double warnFraction = 0.6;           // for HighIsGood = false: from this fraction of the range the bar is amber, from badFraction red
    double badFraction = 0.85;
    int levelColumn = -1;                // colour the bar by another numeric column instead (TX Log: the peak SWR), -1 = by the bar's own length
    double levelWarn = 0.0;              // amber from this value of the level column
    double levelBad = 0.0;               // red from this value
    QString emptyText = "Nothing to show yet.";
    bool numberRows = false;             // put the row number before the title (favourite slots)
    bool skipEmptyTitle = false;         // leave out rows whose title cell is empty (unused slots)
    bool flashNew = false;               // a row that appears after the list was first filled gets an amber edge for a few seconds (FreeDV Reporter)
    bool clickEmits = false;             // a click also emits cellClicked (a click tunes a favourite)
};

class TableLookBoard : public QWidget {
public:
    TableLookBoard(QTableWidget* table, TableLookSpec spec, QWidget* parent);

    [[nodiscard]] int Look() const { return _look; }   // 0 classic, 1 highlighted list, 2 cards
    void SetLook(int look);
    /// The "Look" submenu for the window's right-click menu.
    void AddLookMenu(QMenu& menu);
    std::function<void()> lookChanged;   // the window shows the table or the board

protected:
    void paintEvent(QPaintEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    struct Item {
        QString title;
        QString subtitle;
        QStringList details;
        double meter = -1.0;       // 0..1, -1 = none
        QString meterText;
        int meterLevel = 0;        // 0 good, 1 warn, 2 bad
        int row = 0;               // the table row
        QString key;               // title and subtitle: what makes a row the same row on the next refresh
    };
    void Collect();
    void Schedule();
    void Draw(QPainter& p);
    [[nodiscard]] int HitAt(const QPointF& at) const;

    QTableWidget* _table;
    TableLookSpec _spec;
    int _look = 0;
    int _scroll = 0;                       // first item shown (list) or first card row (cards)
    std::vector<Item> _items;
    std::vector<std::pair<QRectF, int>> _hits;   // rectangle -> table row
    bool _pending = false;
    bool _dirty = true;
    QElapsedTimer _age;                    // the rows are also re-read every 1.5 s, for changes that send no model signal (a drop-down in a cell, a hidden row)
    QHash<QString, qint64> _flash;         // row key -> when its amber edge ends
    QSet<QString> _seen;
    bool _primed = false;
    int _wheelAcc = 0;                     // wheel movement not yet worth a whole step (touchpads send small amounts)                    // the rows are re-read from the table only after it changed
};

/// Puts the board into `layout` right after `table`, hides the table while a drawn look is chosen, and returns the board.
TableLookBoard* AttachTableLooks(QTableWidget* table, QLayout* layout, TableLookSpec spec);

} // namespace hl2::gui
