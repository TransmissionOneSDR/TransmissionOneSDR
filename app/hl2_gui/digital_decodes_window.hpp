#pragma once

#include <QDateTime>
#include "digital_decode_row.hpp"
#include <QMainWindow>
#include <QString>

class QCheckBox;
class QCloseEvent;
class QTableWidget;
class QTableWidgetItem;
class QTimer;
class QShowEvent;

// Digital Decodes window, 2026-10-05 - a floating window listing every FT8,
// FT4 and WSPR decode in one table (user: "can you add the option for a
// floating window that can list the data coming from ft8, ft4 and wspr").
// Same hide-not-close/lazily-constructed/geometry-persisted shape as
// RxSpotsWindow/LogbookWindow.
//
// New decodes show in the accent colour and pulse for a few seconds as they arrive, then settle to normal (2026-10-05, user request).
//
// MainWindow keeps the bounded history itself (so decodes that arrive while
// this window has never been opened are still listed when it first is) and
// pushes each new row through AddRow; this class only displays.
namespace hl2::gui {

class MainWindow;



class DigitalDecodesWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit DigitalDecodesWindow(MainWindow* mainWindow, QWidget* parent = nullptr);

    DigitalDecodesWindow(const DigitalDecodesWindow&) = delete;
    DigitalDecodesWindow& operator=(const DigitalDecodesWindow&) = delete;

    void AddRow(const DigitalDecodeRow& row);
    void ClearAll();   // the Clear button; also used by the Digital Decodes HUD list

protected:
    void closeEvent(QCloseEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void BuildUi();
    void ApplyLook();   // the table, or the chosen drawn layout
    class DecodeBoard* _board = nullptr;
    QTableWidgetItem* AppendToTable(const DigitalDecodeRow& row);   // returns the new row's first cell
    void ApplyFilters();
    void PulseFreshRows(); // timer tick: colours the newest decodes and fades them out

    MainWindow* _mainWindow; // not owned
    QTableWidget* _table = nullptr;
    QCheckBox* _showFt8 = nullptr;
    QCheckBox* _showFt4 = nullptr;
    QCheckBox* _showWspr = nullptr;
    QCheckBox* _showJtty = nullptr;
    QCheckBox* _showCw = nullptr;
    QCheckBox* _showRtty = nullptr;
    QCheckBox* _showPsk31 = nullptr;
    QCheckBox* _showJt9 = nullptr;
    QCheckBox* _showJt65 = nullptr;
    class QLabel* _hint = nullptr;
    QCheckBox* _autoScroll = nullptr;
    QTimer* _pulseTimer = nullptr;
    int _sortColumn = -1;                          // -1 = arrival order; otherwise the column the operator clicked to sort by
    Qt::SortOrder _sortOrder = Qt::AscendingOrder;
    qint64 _arrivalCounter = 0;   // numbers rows as they arrive, so "oldest" survives any sort order
};

} // namespace hl2::gui
