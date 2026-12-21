#pragma once

#include <QMainWindow>

class QCloseEvent;
class QShowEvent;
class QTableWidget;
class QLabel;
namespace hl2::gui { class TableLookBoard; }

namespace hl2::gui {

/// View > TX Log: a per-band summary of the transmit log (samples, average and peak forward power, average and peak SWR, last used).
class TxLogWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit TxLogWindow(QWidget* parent = nullptr);

    void Refresh();

protected:
    void showEvent(QShowEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    QTableWidget* _table = nullptr;
    QLabel* _note = nullptr;
    hl2::gui::TableLookBoard* _lookBoard = nullptr;
};

} // namespace hl2::gui
