#include "window_placement.hpp"
#include "window_options_menu.hpp"
#include "reminders_window.hpp"

#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTimeEdit>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimeZone>
#include <QUrl>
#include <QVBoxLayout>

#include "reminder_service.hpp"
#include "table_look_board.hpp"
#include "theme.hpp"
#include <QMenu>

namespace hl2::gui {

namespace {

QString UtcText(std::chrono::sys_seconds t) {
    return QDateTime::fromSecsSinceEpoch(static_cast<qint64>(t.time_since_epoch().count()), QTimeZone::UTC).toString("ddd d MMM  HH:mm");
}

QTableWidget* MakeTable(const QStringList& headers, QWidget* parent) {
    auto* table = new QTableWidget(0, headers.size(), parent);
    table->setHorizontalHeaderLabels(headers);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->verticalHeader()->hide();
    table->horizontalHeader()->setStretchLastSection(true);
    return table;
}

void AddRow(QTableWidget* table, const QStringList& cells) {
    const int row = table->rowCount();
    table->insertRow(row);
    for (int c = 0; c < cells.size(); ++c) table->setItem(row, c, new QTableWidgetItem(cells[c]));
}

} // namespace

RemindersWindow::RemindersWindow(ReminderService* service, QWidget* parent) : QMainWindow(parent), _service(service) {
    EnableWindowOptionsMenu(this, {true, {}, {}, true, {}, {}, [this](QMenu& menu) { if (_lookBoard) _lookBoard->AddLookMenu(menu); }});   // right-click: this window's tick boxes and drop-downs, and the look (all four lists together)
    OfferHudInOptionsMenu(this, "reminders");
    setWindowTitle("Reminders and Events");
    MarkAsPanel(this);
    resize(760, 460);
    RememberPlacement(this, "remindersWindow/geometry");   // the same place, on the same screen, next time (2026-11-22)
    auto* tabs = new QTabWidget(this);
    setCentralWidget(tabs);

    // ---- Contests: the WA7BNM calendar ----
    {
        auto* page = new QWidget(tabs);
        auto* layout = new QVBoxLayout(page);
        _contestTable = MakeTable({"Starts (UTC)", "Ends (UTC)", "Contest"}, page);
        _contestTable->setColumnWidth(0, 150);
        _contestTable->setColumnWidth(1, 150);
        layout->addWidget(_contestTable, 1);
        {
            TableLookSpec lookSpec;   // the drawn looks of this list (one setting for all four lists)
            lookSpec.settingsKey = "remindersWindow/look";
            lookSpec.title = 2;
            lookSpec.subtitle = {0, 1};
            lookSpec.details = {};
            lookSpec.emptyText = "Nothing here yet.";
            TableLookBoard* board = AttachTableLooks(_contestTable, layout, lookSpec);
            if (!_lookBoard) {
                _lookBoard = board;
            } else {
                _otherBoards.push_back(board);
            }
        }
        auto* row = new QHBoxLayout();
        _contestAlerts = new QCheckBox("Remind me about contests", page);
        _contestAlerts->setChecked(_service->ContestAlertsOn());
        _contestLead = new QSpinBox(page);
        _contestLead->setRange(1, 1440);
        _contestLead->setSuffix(" min before");
        _contestLead->setValue(_service->ContestLeadMinutes());
        auto* refresh = new QPushButton("Refresh now", page);
        auto* open = new QPushButton("Open details", page);
        _contestStatus = new QLabel(page);
        MoveToOptionsMenu(_contestAlerts);
        MoveToOptionsMenu(refresh);
        row->addWidget(new QLabel("Contest reminder:", page));
        row->addWidget(_contestLead);
        row->addWidget(open);
        row->addStretch(1);
        auto* alertState = new QLabel(page);
        const auto showAlertState = [alertState](bool on) {
            alertState->setText(QString("Reminders %1 - right-click for options").arg(on ? "on" : "off"));
        };
        showAlertState(_contestAlerts->isChecked());
        connect(_contestAlerts, &QCheckBox::toggled, alertState, showAlertState);
        row->addWidget(alertState);
        layout->addLayout(row);
        layout->addWidget(_contestStatus);
        auto* credit = new QLabel("Contest dates: WA7BNM Contest Calendar (contestcalendar.com). Ham radio contests only.", page);
        credit->setStyleSheet("color: #9aa4b0;");
        layout->addWidget(credit);
        tabs->addTab(page, "Contests");
        connect(_contestAlerts, &QCheckBox::toggled, this, [this](bool on) { _service->SetContestAlerts(on); });
        connect(_contestLead, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int m) { _service->SetContestLeadMinutes(m); });
        connect(refresh, &QPushButton::clicked, this, [this] { _service->RefreshContests(true); });
        connect(open, &QPushButton::clicked, this, [this] {
            const int row = _contestTable->currentRow();
            if (row < 0 || row >= static_cast<int>(_service->Contests().size())) return;
            const QString url = QString::fromStdString(_service->Contests()[static_cast<size_t>(row)].url);
            if (url.startsWith("https://")) QDesktopServices::openUrl(QUrl(url));
        });
        connect(_service, &ReminderService::ContestsUpdated, this, [this] { RefreshContestTable(); });
    }

    // ---- My events: special events, CB competitions, nets ----
    {
        auto* page = new QWidget(tabs);
        auto* layout = new QVBoxLayout(page);
        _ownTable = MakeTable({"Starts (UTC)", "Ends (UTC)", "Type", "Repeats", "Event"}, page);
        _ownTable->setColumnWidth(0, 140);
        _ownTable->setColumnWidth(1, 140);
        _ownTable->setColumnWidth(2, 100);
        _ownTable->setColumnWidth(3, 70);
        layout->addWidget(_ownTable, 1);
        {
            TableLookSpec lookSpec;   // the drawn looks of this list (one setting for all four lists)
            lookSpec.settingsKey = "remindersWindow/look";
            lookSpec.title = 4;
            lookSpec.subtitle = {0, 1};
            lookSpec.details = {2, 3};
            lookSpec.emptyText = "Nothing here yet.";
            TableLookBoard* board = AttachTableLooks(_ownTable, layout, lookSpec);
            if (!_lookBoard) {
                _lookBoard = board;
            } else {
                _otherBoards.push_back(board);
            }
        }
        auto* row = new QHBoxLayout();
        auto* add = new QPushButton("Add...", page);
        auto* edit = new QPushButton("Edit...", page);
        auto* remove = new QPushButton("Delete", page);
        _ownLead = new QSpinBox(page);
        _ownLead->setRange(1, 1440);
        _ownLead->setSuffix(" min before");
        _ownLead->setValue(_service->OwnLeadMinutes());
        row->addWidget(add);
        row->addWidget(edit);
        row->addWidget(remove);
        row->addWidget(new QLabel("Remind", page));
        row->addWidget(_ownLead);
        row->addStretch(1);
        layout->addLayout(row);
        auto* hint = new QLabel("For special-event stations, CB competitions, nets and anything else you want to be told about. There is no free list of these to "
                                "download, so add the ones you care about (times in UTC); weekly nets can repeat.", page);
        hint->setWordWrap(true);
        hint->setStyleSheet("color: #9aa4b0;");
        layout->addWidget(hint);
        tabs->addTab(page, "My events");
        connect(add, &QPushButton::clicked, this, [this] { EditOwn(-1); });
        connect(edit, &QPushButton::clicked, this, [this] { EditOwn(_ownTable->currentRow()); });
        connect(_ownTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int) { EditOwn(row); });
        connect(remove, &QPushButton::clicked, this, [this] {
            const int row = _ownTable->currentRow();
            if (row < 0) return;
            _service->RemoveOwnEvent(static_cast<size_t>(row));
            RefreshOwnTable();
        });
        connect(_ownLead, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int m) { _service->SetOwnLeadMinutes(m); });
    }

    // ---- Shortwave: the broadcasts being watched ----
    {
        auto* page = new QWidget(tabs);
        auto* layout = new QVBoxLayout(page);
        _watchTable = MakeTable({"Watching for", "Frequency", "Reminder", "Tunes"}, page);
        _watchTable->setColumnWidth(0, 300);
        _watchTable->setColumnWidth(1, 110);
        layout->addWidget(_watchTable, 1);
        {
            TableLookSpec lookSpec;   // the drawn looks of this list (one setting for all four lists)
            lookSpec.settingsKey = "remindersWindow/look";
            lookSpec.title = 0;
            lookSpec.subtitle = {1};
            lookSpec.details = {2, 3};
            lookSpec.emptyText = "Nothing here yet.";
            TableLookBoard* board = AttachTableLooks(_watchTable, layout, lookSpec);
            if (!_lookBoard) {
                _lookBoard = board;
            } else {
                _otherBoards.push_back(board);
            }
        }
        auto* row = new QHBoxLayout();
        auto* add = new QPushButton("Add...", page);
        auto* remove = new QPushButton("Delete", page);
        row->addWidget(add);
        row->addWidget(remove);
        row->addStretch(1);
        layout->addLayout(row);
        auto* hint = new QLabel("Reminds you shortly before a scheduled broadcast starts (from the EiBi schedule). A name, language, target area or country all work. "
                                "You can also right-click a row in the Shortwave stations HUD and choose Remind me. Clicking the alert line tunes RX1 to it.", page);
        hint->setWordWrap(true);
        hint->setStyleSheet("color: #9aa4b0;");
        layout->addWidget(hint);
        tabs->addTab(page, "Shortwave");
        connect(add, &QPushButton::clicked, this, [this] {
            QDialog dialog(this);
            dialog.setWindowTitle("Watch a shortwave broadcast");
            auto* form = new QFormLayout(&dialog);
            auto* text = new QLineEdit(&dialog);
            text->setPlaceholderText("a station, language, target area or country, e.g. BBC, Spanish, NAm");
            auto* khz = new QDoubleSpinBox(&dialog);
            khz->setRange(0.0, 30000.0);
            khz->setDecimals(1);
            khz->setSpecialValueText("any");
            khz->setSuffix(" kHz");
            auto* lead = new QSpinBox(&dialog);
            lead->setRange(1, 120);
            lead->setValue(5);
            lead->setSuffix(" min before");
            auto* receiver = new QComboBox(&dialog);
            receiver->addItem("RX1", 1);
            receiver->addItem("RX2", 2);
            form->addRow("Watch for", text);
            form->addRow("Only on", khz);
            form->addRow("Remind", lead);
            form->addRow("Click tunes", receiver);
            auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
            form->addRow(buttons);
            connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
            connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
            if (dialog.exec() != QDialog::Accepted || text->text().trimmed().isEmpty()) return;
            _service->AddWatch({text->text().trimmed().toStdString(), khz->value(), lead->value(), receiver->currentData().toInt()});
            RefreshWatchTable();
        });
        connect(remove, &QPushButton::clicked, this, [this] {
            const int row = _watchTable->currentRow();
            if (row < 0) return;
            _service->RemoveWatch(static_cast<size_t>(row));
            RefreshWatchTable();
        });
    }

    // ---- Scheduled recordings: record the receive audio at set times ----
    {
        auto* page = new QWidget(tabs);
        auto* layout = new QVBoxLayout(page);
        _recordTable = MakeTable({"Starts (UTC)", "Length", "Repeats", "Receiver", "Tune to", "Name"}, page);
        _recordTable->setColumnWidth(0, 140);
        _recordTable->setColumnWidth(1, 70);
        _recordTable->setColumnWidth(2, 70);
        _recordTable->setColumnWidth(3, 70);
        _recordTable->setColumnWidth(4, 130);
        layout->addWidget(_recordTable, 1);
        {
            TableLookSpec lookSpec;   // the drawn looks of this list (one setting for all four lists)
            lookSpec.settingsKey = "remindersWindow/look";
            lookSpec.title = 5;
            lookSpec.subtitle = {0};
            lookSpec.details = {1, 2, 3, 4};
            lookSpec.emptyText = "Nothing here yet.";
            TableLookBoard* board = AttachTableLooks(_recordTable, layout, lookSpec);
            if (!_lookBoard) {
                _lookBoard = board;
            } else {
                _otherBoards.push_back(board);
            }
        }
        auto* row = new QHBoxLayout();
        auto* add = new QPushButton("Add...", page);
        auto* edit = new QPushButton("Edit...", page);
        auto* remove = new QPushButton("Delete", page);
        row->addWidget(add);
        row->addWidget(edit);
        row->addWidget(remove);
        row->addStretch(1);
        layout->addLayout(row);
        auto* hint = new QLabel("Records the receive audio (the same WAV recording as File > Record receive audio, kept in Documents) at the times you set, for nets, "
                                "beacons and broadcasts you cannot be there for. The program must be running and the radio connected. If a frequency is set, the chosen receiver is tuned to "
                                "it when the recording starts and stays there afterwards. A slot can be up to 3 hours. Nothing starts while you are transmitting.", page);
        hint->setWordWrap(true);
        hint->setStyleSheet("color: #9aa4b0;");
        layout->addWidget(hint);
        tabs->addTab(page, "Recordings");
        if (_lookBoard) {   // choosing a look on any tab is meant for all four lists
            const auto first = _lookBoard->lookChanged;
            _lookBoard->lookChanged = [this, first] {
                first();
                for (TableLookBoard* other : _otherBoards) other->SetLook(_lookBoard->Look());
            };
        }
        connect(add, &QPushButton::clicked, this, [this] { EditRecording(-1); });
        connect(edit, &QPushButton::clicked, this, [this] { EditRecording(_recordTable->currentRow()); });
        connect(_recordTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int) { EditRecording(row); });
        connect(remove, &QPushButton::clicked, this, [this] {
            const int row = _recordTable->currentRow();
            if (row < 0) return;
            _service->RemoveRecording(static_cast<size_t>(row));
            RefreshRecordTable();
        });
    }

    RefreshContestTable();
    RefreshOwnTable();
    RefreshWatchTable();
    RefreshRecordTable();
}

void RemindersWindow::RefreshRecordTable() {
    _recordTable->setRowCount(0);
    for (const auto& e : _service->Recordings()) {
        const int minutes = static_cast<int>(std::chrono::duration_cast<std::chrono::minutes>(e.end - e.start).count());
        const QString repeat = e.repeatDays == 0 ? "once" : e.repeatDays == 1 ? "daily" : e.repeatDays == 7 ? "weekly" : QString("every %1 d").arg(e.repeatDays);
        const QString tune = e.freqKhz > 0.0 ? QString("%1 kHz %2").arg(e.freqKhz, 0, 'f', 1).arg(QString::fromStdString(e.mode)).trimmed() : QString("(as it is)");
        AddRow(_recordTable, {UtcText(e.start), QString("%1 min").arg(minutes), repeat, QString("RX%1").arg(e.receiver), tune, QString::fromStdString(e.title)});
    }
}

void RemindersWindow::EditRecording(int row) {
    const bool isNew = row < 0 || row >= static_cast<int>(_service->Recordings().size());
    hl2::swl::CalendarEvent event;
    if (!isNew) {
        event = _service->Recordings()[static_cast<size_t>(row)];
    } else {
        const auto start = std::chrono::floor<std::chrono::hours>(std::chrono::system_clock::now()) + std::chrono::hours{1};
        event.start = std::chrono::time_point_cast<std::chrono::seconds>(start);
        event.end = event.start + std::chrono::minutes{30};
    }
    QDialog dialog(this);
    dialog.setWindowTitle(isNew ? "Schedule a recording" : "Edit scheduled recording");
    auto* form = new QFormLayout(&dialog);
    auto* title = new QLineEdit(QString::fromStdString(event.title), &dialog);
    title->setPlaceholderText("e.g. Sunday CB net, WWV, BBC World Service");
    auto* start = new QDateTimeEdit(QDateTime::fromSecsSinceEpoch(static_cast<qint64>(event.start.time_since_epoch().count()), QTimeZone::UTC), &dialog);
    start->setTimeZone(QTimeZone::UTC);
    start->setDisplayFormat("ddd d MMM yyyy  HH:mm 'UTC'");
    start->setCalendarPopup(true);
    auto* length = new QSpinBox(&dialog);
    length->setRange(1, 180);
    length->setSuffix(" minutes");
    length->setValue(std::clamp(static_cast<int>(std::chrono::duration_cast<std::chrono::minutes>(event.end - event.start).count()), 1, 180));
    auto* repeat = new QComboBox(&dialog);
    repeat->addItem("Once", 0);
    repeat->addItem("Every day", 1);
    repeat->addItem("Every week", 7);
    repeat->setCurrentIndex(std::max(0, repeat->findData(event.repeatDays)));
    auto* receiver = new QComboBox(&dialog);
    receiver->addItem("RX1", 1);
    receiver->addItem("RX2 (must be switched on)", 2);
    receiver->setCurrentIndex(event.receiver == 2 ? 1 : 0);
    auto* khz = new QDoubleSpinBox(&dialog);
    khz->setRange(0.0, 60000.0);
    khz->setDecimals(1);
    khz->setSpecialValueText("leave the radio as it is");
    khz->setSuffix(" kHz");
    khz->setValue(event.freqKhz);
    auto* mode = new QComboBox(&dialog);
    mode->addItems({"(leave as it is)", "USB", "LSB", "AM", "FM", "CW"});
    mode->setCurrentText(event.mode.empty() ? QString("(leave as it is)") : QString::fromStdString(event.mode));
    form->addRow("Name", title);
    form->addRow("Starts", start);
    form->addRow("Length", length);
    form->addRow("Repeats", repeat);
    form->addRow("Receiver", receiver);
    form->addRow("Tune it to", khz);
    form->addRow("Mode", mode);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted || title->text().trimmed().isEmpty()) return;
    event.title = title->text().trimmed().toStdString();
    event.category = "Recording";
    event.start = std::chrono::sys_seconds{std::chrono::seconds{start->dateTime().toSecsSinceEpoch()}};
    event.end = event.start + std::chrono::minutes{length->value()};
    event.repeatDays = repeat->currentData().toInt();
    event.receiver = receiver->currentData().toInt();
    event.freqKhz = khz->value();
    event.mode = mode->currentIndex() == 0 ? std::string() : mode->currentText().toStdString();
    if (isNew) _service->AddRecording(event);
    else _service->ReplaceRecording(static_cast<size_t>(row), event);
    RefreshRecordTable();
}

void RemindersWindow::closeEvent(QCloseEvent* event) {
    hide();
    event->ignore();
}

void RemindersWindow::RefreshContestTable() {
    _contestTable->setRowCount(0);
    for (const auto& e : _service->Contests()) AddRow(_contestTable, {UtcText(e.start), UtcText(e.end), QString::fromStdString(e.title)});
    _contestStatus->setText(_service->ContestStatus());
}

void RemindersWindow::RefreshOwnTable() {
    _ownTable->setRowCount(0);
    for (const auto& e : _service->OwnEvents()) {
        const QString repeat = e.repeatDays == 0 ? "once" : e.repeatDays == 1 ? "daily" : e.repeatDays == 7 ? "weekly" : QString("every %1 d").arg(e.repeatDays);
        AddRow(_ownTable, {UtcText(e.start), UtcText(e.end), QString::fromStdString(e.category), repeat, QString::fromStdString(e.title)});
    }
}

void RemindersWindow::RefreshWatchTable() {
    _watchTable->setRowCount(0);
    for (const auto& w : _service->Watches()) {
        AddRow(_watchTable, {QString::fromStdString(w.text), w.khz > 0.0 ? QString::number(w.khz, 'f', 1) + " kHz" : QString("any"), QString("%1 min before").arg(w.leadMinutes), QString("RX%1").arg(w.receiver)});
    }
}

void RemindersWindow::EditOwn(int row) {
    const bool isNew = row < 0 || row >= static_cast<int>(_service->OwnEvents().size());
    hl2::swl::CalendarEvent event;
    if (!isNew) {
        event = _service->OwnEvents()[static_cast<size_t>(row)];
    } else {
        const auto start = std::chrono::floor<std::chrono::hours>(std::chrono::system_clock::now()) + std::chrono::hours{24};
        event.start = std::chrono::time_point_cast<std::chrono::seconds>(start);
        event.end = event.start + std::chrono::hours{1};
        event.category = "Special event";
    }
    QDialog dialog(this);
    dialog.setWindowTitle(isNew ? "Add an event" : "Edit event");
    auto* form = new QFormLayout(&dialog);
    auto* title = new QLineEdit(QString::fromStdString(event.title), &dialog);
    title->setPlaceholderText("e.g. GB5ABC special event, CB DX weekend, Sunday net");
    auto* category = new QComboBox(&dialog);
    category->addItems({"Special event", "CB", "Contest", "Other"});
    category->setCurrentText(QString::fromStdString(event.category));
    auto* start = new QDateTimeEdit(QDateTime::fromSecsSinceEpoch(static_cast<qint64>(event.start.time_since_epoch().count()), QTimeZone::UTC), &dialog);
    start->setTimeZone(QTimeZone::UTC);
    start->setDisplayFormat("ddd d MMM yyyy  HH:mm 'UTC'");
    start->setCalendarPopup(true);
    auto* hours = new QSpinBox(&dialog);
    hours->setRange(1, 24 * 60);
    hours->setSuffix(" hours");
    hours->setValue(std::max<int>(1, static_cast<int>(std::chrono::duration_cast<std::chrono::hours>(event.end - event.start).count())));
    auto* repeat = new QComboBox(&dialog);
    repeat->addItem("Once", 0);
    repeat->addItem("Every day", 1);
    repeat->addItem("Every week", 7);
    repeat->setCurrentIndex(std::max(0, repeat->findData(event.repeatDays)));
    form->addRow("Event", title);
    form->addRow("Type", category);
    form->addRow("Starts", start);
    form->addRow("Lasts", hours);
    form->addRow("Repeats", repeat);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    form->addRow(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted || title->text().trimmed().isEmpty()) return;
    event.title = title->text().trimmed().toStdString();
    event.category = category->currentText().toStdString();
    const qint64 startSecs = start->dateTime().toSecsSinceEpoch();
    event.start = std::chrono::sys_seconds{std::chrono::seconds{startSecs}};
    event.end = event.start + std::chrono::hours{hours->value()};
    event.repeatDays = repeat->currentData().toInt();
    if (isNew) _service->AddOwnEvent(event);
    else _service->ReplaceOwnEvent(static_cast<size_t>(row), event);
    RefreshOwnTable();
}

} // namespace hl2::gui
