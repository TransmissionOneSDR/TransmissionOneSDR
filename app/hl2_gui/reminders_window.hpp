#pragma once

#include <QMainWindow>

class QCheckBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QTableWidget;
#include <vector>
namespace hl2::gui { class TableLookBoard; }

namespace hl2::gui {

class ReminderService;

/// View > Reminders and Events (user, 2026-10-31): the contest calendar (ham contests, with a tick to be reminded about them), the operator's
/// own events (special-event stations, CB competitions, nets; once or repeating) and the shortwave broadcasts being watched. Times are UTC.
class RemindersWindow : public QMainWindow {
    Q_OBJECT

public:
    RemindersWindow(ReminderService* service, QWidget* parent = nullptr);

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void RefreshContestTable();
    void RefreshOwnTable();
    void RefreshWatchTable();
    void RefreshRecordTable();
    void EditRecording(int row);   // -1 = a new scheduled recording
    void EditOwn(int row);   // -1 = a new event

    ReminderService* _service;
    QTableWidget* _contestTable = nullptr;
    std::vector<hl2::gui::TableLookBoard*> _otherBoards;
    hl2::gui::TableLookBoard* _lookBoard = nullptr;   // the first tab's board: the Look menu works all four tabs together
    QLabel* _contestStatus = nullptr;
    QCheckBox* _contestAlerts = nullptr;
    QSpinBox* _contestLead = nullptr;
    QTableWidget* _ownTable = nullptr;
    QSpinBox* _ownLead = nullptr;
    QTableWidget* _watchTable = nullptr;
    QTableWidget* _recordTable = nullptr;
};

} // namespace hl2::gui
