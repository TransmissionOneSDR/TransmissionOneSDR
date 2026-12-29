#include "shortwave_window.hpp"
#include "window_options_menu.hpp"
#include <QMenu>

#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

#include "hl2/swl/eibi.hpp"
#include "radio_constants.hpp"
#include "shortwave_schedule.hpp"
#include "table_look_board.hpp"
#include "theme.hpp"

namespace hl2::gui {

namespace {
constexpr int kMaxRows = 20000; // the whole season's file is about 11000 lines, so nothing is cut off (rows past the cap would be the high bands)

QString TimeText(int minute) {
    if (minute >= 1440) minute = 0;
    return QString("%1:%2").arg(minute / 60, 2, 10, QChar('0')).arg(minute % 60, 2, 10, QChar('0'));
}
} // namespace

ShortwaveWindow::ShortwaveWindow(ShortwaveSchedule* schedule, QWidget* parent) : QMainWindow(parent), _schedule(schedule) {
    EnableWindowOptionsMenu(this, {true, {}, {}, true, {}, {}, [this](QMenu& menu) { if (_lookBoard) _lookBoard->AddLookMenu(menu); }});   // right-click: this window's tick boxes and drop-downs, and the look
    OfferHudInOptionsMenu(this, "shortwave");
    setWindowTitle("Transmission One SDR - Shortwave Station List");
    MarkAsPanel(this);

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);

    auto* filterRow = new QHBoxLayout;
    _bandCombo = new QComboBox(central);
    _bandCombo->addItem("All bands");
    for (int i = static_cast<int>(kBands.size()); i < FirstVhfComboIndex(); ++i) _bandCombo->addItem(BandForComboIndex(i)->Name, i);
    _filterEdit = new QLineEdit(central);
    _filterEdit->setPlaceholderText("Filter: station, language, target area, country...");
    _filterEdit->setClearButtonEnabled(true);
    _onAirCheck = new QCheckBox("On air now", central);
    _onAirCheck->setChecked(true);
    filterRow->addWidget(_filterEdit, 1);
    _followCombo = new QComboBox(central);
    _followCombo->addItems({"Follow: off", "Follow RX1", "Follow RX2"});
    _bandCombo->setProperty("optionsMenuText", "Band");
    _followCombo->setProperty("optionsMenuText", "Follow a receiver");
    for (QWidget* control : {static_cast<QWidget*>(_bandCombo), static_cast<QWidget*>(_onAirCheck), static_cast<QWidget*>(_followCombo)})
        MoveToOptionsMenu(control);
    layout->addLayout(filterRow);

    _table = new QTableWidget(0, 7, central);
    _table->setHorizontalHeaderLabels({"kHz", "Station", "Language", "Target", "Country", "From (UTC)", "To (UTC)"});
    _table->setSelectionBehavior(QAbstractItemView::SelectRows);
    _table->setSelectionMode(QAbstractItemView::SingleSelection);
    _table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _table->verticalHeader()->setVisible(false);
    _table->horizontalHeader()->setStretchLastSection(true);
    _table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    layout->addWidget(_table, 1);
    TableLookSpec lookSpec;   // the drawn looks: the station and what it broadcasts, with its frequency and times
    lookSpec.settingsKey = "shortwaveWindow/look";
    lookSpec.title = 1;
    lookSpec.subtitle = {2, 3, 4};
    lookSpec.details = {0, 5, 6};
    lookSpec.emptyText = "No broadcasts match.";
    _lookBoard = AttachTableLooks(_table, layout, lookSpec);

    auto* bottom = new QHBoxLayout;
    _status = new QLabel(central);
    _status->setWordWrap(true);
    _tuneRx1Button = new QPushButton("Tune RX1", central);
    _tuneRx2Button = new QPushButton("Tune RX2", central);
    bottom->addWidget(_status, 1);
    bottom->addWidget(_tuneRx1Button);
    bottom->addWidget(_tuneRx2Button);
    layout->addLayout(bottom);
    setCentralWidget(central);
    resize(760, 520);

    QSettings settings;
    if (settings.contains("shortwaveWindow/geometry")) restoreGeometry(settings.value("shortwaveWindow/geometry").toByteArray());
    _onAirCheck->setChecked(settings.value("shortwaveWindow/onAirOnly", true).toBool());
    _bandCombo->setCurrentIndex(std::clamp(settings.value("shortwaveWindow/band", 0).toInt(), 0, _bandCombo->count() - 1));
    _filterEdit->setText(settings.value("shortwaveWindow/filter").toString());
    _followCombo->setCurrentIndex(std::clamp(settings.value("shortwaveWindow/follow", 0).toInt(), 0, 2));

    connect(_bandCombo, &QComboBox::currentIndexChanged, this, [this] { Rebuild(); });
    connect(_filterEdit, &QLineEdit::textChanged, this, [this] { Rebuild(); });
    connect(_onAirCheck, &QCheckBox::toggled, this, [this] { Rebuild(); });
    connect(_followCombo, &QComboBox::currentIndexChanged, this, [this] {
        _lastFollowedKhz = -1.0;
        Rebuild();   // the status line names the choice
        ApplyFollow();
    });
    connect(_tuneRx1Button, &QPushButton::clicked, this, [this] { TuneSelected(1); });
    connect(_tuneRx2Button, &QPushButton::clicked, this, [this] { TuneSelected(2); });
    connect(_table, &QTableWidget::cellDoubleClicked, this, [this] { TuneSelected(_followCombo->currentIndex() == 2 ? 2 : 1); }); // RX2 when following RX2
    connect(_schedule, &ShortwaveSchedule::ScheduleReady, this, [this] { Rebuild(); });

    _timer = new QTimer(this);
    _timer->setInterval(60'000);
    connect(_timer, &QTimer::timeout, this, [this] { Rebuild(); });
    Rebuild();
}

void ShortwaveWindow::Rebuild() {
    // Keep the selected station selected across a refresh (the minute timer, a filter change): the Tune buttons act on it.
    double keepKhz = -1.0;
    QString keepStation;
    if (const int row = _table->currentRow(); row >= 0 && _table->item(row, 0)) {
        keepKhz = _table->item(row, 0)->data(Qt::UserRole).toDouble();
        keepStation = _table->item(row, 1)->text();
    }
    _table->setRowCount(0);
    if (!_schedule->HasSchedule()) {
        _status->setText("No schedule loaded yet - it is downloaded from eibispace.de when this window opens; watch the status bar.");
        return;
    }
    const QDateTime utc = QDateTime::currentDateTimeUtc();
    const QDate date = utc.date();
    const int weekday = date.dayOfWeek() - 1;
    const int minute = utc.time().hour() * 60 + utc.time().minute();
    const bool onAirOnly = _onAirCheck->isChecked();
    const QString text = _filterEdit->text().trimmed();
    const int bandIndex = _bandCombo->currentData().isValid() ? _bandCombo->currentData().toInt() : -1;
    const Band* band = bandIndex >= 0 ? BandForComboIndex(bandIndex) : nullptr;

    std::vector<const hl2::swl::EibiEntry*> rows;
    int matches = 0;
    for (const auto& e : _schedule->Entries()) {
        if (band && (e.khz * 1000.0 < band->LowHz || e.khz * 1000.0 > band->HighHz)) continue;
        if (onAirOnly && !hl2::swl::IsOnAir(e, weekday, date.month(), date.day(), minute)) continue;
        if (!text.isEmpty()) {
            const bool hit = QString::fromStdString(e.station).contains(text, Qt::CaseInsensitive) ||
                             QString::fromStdString(e.language).contains(text, Qt::CaseInsensitive) ||
                             QString::fromStdString(hl2::swl::LanguageName(e.language)).contains(text, Qt::CaseInsensitive) ||
                             QString::fromStdString(e.target).contains(text, Qt::CaseInsensitive) ||
                             QString::fromStdString(e.country).contains(text, Qt::CaseInsensitive);
            if (!hit) continue;
        }
        ++matches;
        if (static_cast<int>(rows.size()) < kMaxRows) rows.push_back(&e);
    }
    std::stable_sort(rows.begin(), rows.end(), [](const auto* a, const auto* b) {
        return a->khz != b->khz ? a->khz < b->khz : a->startMinute < b->startMinute;
    });

    // Sorting stays off while the rows are filled (it would move rows under the loop), then comes back on in the user's chosen order.
    const int sortColumn = _table->horizontalHeader()->sortIndicatorSection();
    const Qt::SortOrder sortOrder = _table->horizontalHeader()->sortIndicatorOrder();
    _table->setSortingEnabled(false);
    _table->setRowCount(static_cast<int>(rows.size()));
    for (int r = 0; r < static_cast<int>(rows.size()); ++r) {
        const auto& e = *rows[static_cast<size_t>(r)];
        auto* khz = new QTableWidgetItem;
        khz->setData(Qt::DisplayRole, e.khz); // a number, so the column sorts numerically
        khz->setData(Qt::UserRole, e.khz);
        _table->setItem(r, 0, khz);
        _table->setItem(r, 1, new QTableWidgetItem(QString::fromStdString(e.station)));
        _table->setItem(r, 2, new QTableWidgetItem(QString::fromStdString(hl2::swl::LanguageName(e.language))));
        _table->setItem(r, 3, new QTableWidgetItem(QString::fromStdString(e.target)));
        _table->setItem(r, 4, new QTableWidgetItem(QString::fromStdString(e.country)));
        _table->setItem(r, 5, new QTableWidgetItem(TimeText(e.startMinute)));
        _table->setItem(r, 6, new QTableWidgetItem(TimeText(e.endMinute)));
    }
    _table->setSortingEnabled(true);
    _table->sortByColumn(sortColumn < 0 ? 0 : sortColumn, sortColumn < 0 ? Qt::AscendingOrder : sortOrder);
    for (int r = 0; r < _table->rowCount() && keepKhz > 0.0; ++r) {
        if (_table->item(r, 0)->data(Qt::UserRole).toDouble() == keepKhz && _table->item(r, 1)->text() == keepStation) {
            _table->selectRow(r);
            break;
        }
    }
    QString status = QString("%1 broadcasts%2 (UTC %3).").arg(matches).arg(onAirOnly ? " on the air now" : "").arg(TimeText(minute));
    if (matches > kMaxRows) status += QString(" Showing the first %1 - narrow it with the band or filter.").arg(kMaxRows);
    status += " Published schedule, not what is received.";
    status = QString("%1%2: %3 Right-click for options.")
                 .arg(_bandCombo->currentText(), _followCombo->currentIndex() == 0 ? QString() : ", " + _followCombo->currentText(), status);
    _status->setText(status);
}

void ShortwaveWindow::SetReceiverFrequenciesKhz(double rx1Khz, double rx2Khz) {
    _rx1Khz = rx1Khz;
    _rx2Khz = rx2Khz;
    if (isVisible()) ApplyFollow();
}

void ShortwaveWindow::ApplyFollow() {
    const int follow = _followCombo->currentIndex();
    if (follow == 0) return;
    const double khz = follow == 1 ? _rx1Khz : _rx2Khz;
    if (khz <= 0.0 || std::abs(khz - _lastFollowedKhz) < 1.0) return;
    _lastFollowedKhz = khz;
    // The band the receiver is in (or all bands when it is outside the shortwave broadcast bands).
    int comboRow = 0;
    for (int i = 1; i < _bandCombo->count(); ++i) {
        const Band* band = BandForComboIndex(_bandCombo->itemData(i).toInt());
        if (band && khz * 1000.0 >= band->LowHz && khz * 1000.0 <= band->HighHz) {
            comboRow = i;
            break;
        }
    }
    if (_bandCombo->currentIndex() != comboRow) {
        const QSignalBlocker blocker(_bandCombo);
        _bandCombo->setCurrentIndex(comboRow);
    }
    Rebuild();
    int best = -1;
    double bestDistance = 1e9;
    for (int r = 0; r < _table->rowCount(); ++r) {
        const double distance = std::abs(_table->item(r, 0)->data(Qt::UserRole).toDouble() - khz);
        if (distance < bestDistance) {
            bestDistance = distance;
            best = r;
        }
    }
    if (best >= 0) {
        _table->selectRow(best);
        _table->scrollToItem(_table->item(best, 0), QAbstractItemView::PositionAtCenter);
    }
}

void ShortwaveWindow::TuneSelected(int receiver) {
    const int row = _table->currentRow();
    if (row < 0 || !_table->item(row, 0)) {
        _status->setText("Click a station in the list first, then press Tune RX1 or Tune RX2.");
        return;
    }
    emit TuneRequested(_table->item(row, 0)->data(Qt::UserRole).toDouble(), receiver);
}

void ShortwaveWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    _lastFollowedKhz = -1.0;
    if (_followCombo->currentIndex() == 0 || _rx1Khz + _rx2Khz <= 0.0) Rebuild(); // ApplyFollow rebuilds by itself when it acts
    else ApplyFollow();
    _timer->start();
}

void ShortwaveWindow::closeEvent(QCloseEvent* event) {
    QSettings settings;
    settings.setValue("shortwaveWindow/geometry", saveGeometry());
    settings.setValue("shortwaveWindow/onAirOnly", _onAirCheck->isChecked());
    settings.setValue("shortwaveWindow/band", _bandCombo->currentIndex());
    settings.setValue("shortwaveWindow/filter", _filterEdit->text());
    settings.setValue("shortwaveWindow/follow", _followCombo->currentIndex());
    _timer->stop();
    event->ignore();
    hide();
}

} // namespace hl2::gui
