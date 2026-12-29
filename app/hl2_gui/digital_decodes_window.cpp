#include "digital_decodes_window.hpp"
#include "rotator_pointing.hpp"
#include "window_options_menu.hpp"
#include "table_data.hpp"
#include "decode_board.hpp"
#include <QMenu>

#include <QCheckBox>
#include <QLabel>
#include <QBrush>
#include <QColor>
#include <QElapsedTimer>
#include <QTimer>
#include <QDateTime>
#include <cmath>
#include <limits>
#include <QCloseEvent>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QWidget>

#include "main_window.hpp"
#include "pulse_highlight.hpp"
#include "theme.hpp"
#include "window_placement.hpp"

namespace hl2::gui {

namespace {
constexpr int kMaxRows = 1000;
constexpr int kBirthRole = Qt::UserRole + 1; // on the UTC item: when the row arrived (ms since epoch), 0 = old
constexpr int kSeqRole = Qt::UserRole + 2;   // on the UTC item: arrival number, so the oldest row can be found whatever the sort order
enum Column { kColUtc, kColMode, kColSnr, kColFreq, kColMessage, kColCount };

// Numeric sort (same idea as the DX Spots table): the displayed text of SNR, frequency and time would sort alphabetically
// ("-5" after "-24", "14.07" before "7.07"), so these items compare their real value instead.
class NumericItem : public QTableWidgetItem {
public:
    NumericItem(const QString& text, double value) : QTableWidgetItem(text), _value(value) {}
    bool operator<(const QTableWidgetItem& other) const override {
        if (const auto* o = dynamic_cast<const NumericItem*>(&other)) return _value < o->_value;
        return QTableWidgetItem::operator<(other);
    }

private:
    double _value;
};
} // namespace

DigitalDecodesWindow::DigitalDecodesWindow(MainWindow* mainWindow, QWidget* parent)
    : QMainWindow(parent), _mainWindow(mainWindow) {
    EnableWindowOptionsMenu(this, {true, {}, {}, true, {}, {},
        [this](QMenu& menu) { AddDecodeLookMenu(menu, [this] { ApplyLook(); }); }});   // right-click: this window's tick boxes and drop-downs
    OfferHudInOptionsMenu(this, "decodes");
    BuildUi();

    // Everything decoded so far this session, including while this window was closed.
    for (const auto& row : _mainWindow->DigitalDecodeHistory()) AppendToTable(row);
    ApplyFilters();

    QSettings settings;
    if (settings.contains("digitalDecodesWindow/geometry"))
        restoreGeometry(settings.value("digitalDecodesWindow/geometry").toByteArray());
    hl2::gui::KeepOnAScreen(this);
}

void DigitalDecodesWindow::ApplyLook() {
    const bool classic = SavedDecodeLook() == DecodeLook::Classic;
    _table->setVisible(classic);
    _board->setVisible(!classic);
    _board->update();
}

void DigitalDecodesWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    ApplyLook();   // it may have been changed on the HUD
}

void DigitalDecodesWindow::closeEvent(QCloseEvent* event) {
    QSettings settings;
    settings.setValue("digitalDecodesWindow/geometry", saveGeometry());
    event->ignore();
    hide();
}

void DigitalDecodesWindow::BuildUi() {
    setWindowTitle("Transmission One SDR Digital Decodes");
    // Follows RX1's own accent colour choice (user, 2026-10-05), not the app-wide preset.
    MarkAsPanel(this);
    setStyleSheet(PanelStyleSheet());
    resize(640, 420);

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);

    QSettings settings;
    auto makeCheck = [&](const QString& text, const QString& key) {
        auto* box = new QCheckBox(text, central);
        box->setChecked(settings.value("digitalDecodesWindow/" + key, true).toBool());
        connect(box, &QCheckBox::toggled, this, [this, key](bool on) {
            QSettings().setValue("digitalDecodesWindow/" + key, on);
            ApplyFilters();
        });
        box->setProperty("optionsMenuText", "Show " + text);
        MoveToOptionsMenu(box);
        return box;
    };
    _showFt8 = makeCheck("FT8", "showFt8");
    _showFt4 = makeCheck("FT4", "showFt4");
    _showWspr = makeCheck("WSPR", "showWspr");
    _showJtty = makeCheck("JTTY", "showJtty");
    _showCw = makeCheck("CW", "showCw");
    _showRtty = makeCheck("RTTY", "showRtty");
    _showPsk31 = makeCheck("PSK31", "showPsk31");
    _showJt9 = makeCheck("JT9", "showJt9");
    _showJt65 = makeCheck("JT65", "showJt65");
    _autoScroll = new QCheckBox("Auto-scroll", central);
    _autoScroll->setChecked(true);
    MoveToOptionsMenu(_autoScroll);
    auto* clearButton = new QPushButton("Clear", central);
    clearButton->setProperty("optionsMenuText", "Clear the list");
    connect(clearButton, &QPushButton::clicked, this, [this] { ClearAll(); });
    MoveToOptionsMenu(clearButton);
    _hint = new QLabel(central);
    _hint->setWordWrap(true);
    layout->addWidget(_hint);

    _table = new QTableWidget(0, kColCount, central);
    _table->setItemDelegate(new PulseRowDelegate(_table));
    {
        QStringList titles;
        for (const auto& column : tabledata::DecodeColumns()) titles << column.title;
        _table->setHorizontalHeaderLabels(titles);
    }
    _table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _table->setSelectionBehavior(QAbstractItemView::SelectRows);
    _table->setSelectionMode(QAbstractItemView::SingleSelection);
    _table->verticalHeader()->hide();
    _table->horizontalHeader()->setSectionResizeMode(kColMessage, QHeaderView::Stretch);
    _table->setColumnWidth(kColUtc, 80);
    _table->setColumnWidth(kColMode, 56);
    _table->setColumnWidth(kColSnr, 72);
    _table->setColumnWidth(kColFreq, 96);
    // Click a column heading to sort by it (click again to reverse), same as the DX Spots table. Done by hand rather than with
    // setSortingEnabled, so new decodes can be placed in the current order without the table re-sorting after every cell.
    _table->horizontalHeader()->setSectionsClickable(true);
    connect(_table->horizontalHeader(), &QHeaderView::sectionClicked, this, [this](int column) {
        _sortOrder = (column == _sortColumn && _sortOrder == Qt::AscendingOrder) ? Qt::DescendingOrder : Qt::AscendingOrder;
        _sortColumn = column;
        _table->sortByColumn(_sortColumn, _sortOrder);
    });
    AttachPointAntennaMenu(_table, [this](int row) {
        const QTableWidgetItem* message = _table->item(row, kColMessage);
        return message ? DecodeSender(message->text()) : PointSpec{};
    });
    layout->addWidget(_table);
    _board = new DecodeBoard(central);
    layout->addWidget(_board, 1);
    ApplyLook();

    _pulseTimer = new QTimer(this);
    _pulseTimer->setInterval(60);
    connect(_pulseTimer, &QTimer::timeout, this, [this] { PulseFreshRows(); });

    setCentralWidget(central);
}

void DigitalDecodesWindow::AddRow(const DigitalDecodeRow& row) {
    // Respect the user's scrolling: only follow the newest row if already at the bottom or auto-scroll is on.
    QTableWidgetItem* AppendedItem = AppendToTable(row);
    if (auto* item = AppendedItem) item->setData(kBirthRole, QDateTime::currentMSecsSinceEpoch());
    if (_sortColumn >= 0) _table->sortByColumn(_sortColumn, _sortOrder);   // keep the operator's chosen order
    ApplyFilters();
    if (_pulseTimer && !_pulseTimer->isActive()) _pulseTimer->start();
    PulseFreshRows();
    if (_autoScroll && _autoScroll->isChecked()) _table->scrollToBottom();
}

QTableWidgetItem* DigitalDecodesWindow::AppendToTable(const DigitalDecodeRow& row) {
    const int r = _table->rowCount();
    _table->insertRow(r);
    const QStringList cells = tabledata::DecodeCells(row);
    auto* utc = new NumericItem(cells[kColUtc], static_cast<double>(row.utc.toMSecsSinceEpoch()));
    utc->setData(kSeqRole, ++_arrivalCounter);
    auto* mode = new QTableWidgetItem(cells[kColMode]);
    auto* snr = new NumericItem(cells[kColSnr], row.snrDb);
    snr->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    auto* freq = new NumericItem(cells[kColFreq], row.freqHz);
    freq->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    auto* message = new QTableWidgetItem(cells[kColMessage]);
    _table->setItem(r, kColUtc, utc);
    _table->setItem(r, kColMode, mode);
    _table->setItem(r, kColSnr, snr);
    _table->setItem(r, kColFreq, freq);
    _table->setItem(r, kColMessage, message);
    while (_table->rowCount() > kMaxRows) {
        // Drop the oldest decode (lowest arrival number), wherever the current sort has put it.
        int oldest = 0;
        qint64 lowest = std::numeric_limits<qint64>::max();
        for (int i = 0; i < _table->rowCount(); ++i) {
            const qint64 seq = _table->item(i, kColUtc)->data(kSeqRole).toLongLong();
            if (seq < lowest) { lowest = seq; oldest = i; }
        }
        _table->removeRow(oldest);
    }
    return utc;
}

void DigitalDecodesWindow::ApplyFilters() {
    // The filters are in the right-click menu, so the line above the list says what they are hiding.
    QStringList hidden;
    for (const QCheckBox* box : {_showFt8, _showFt4, _showWspr, _showJtty, _showCw, _showRtty, _showPsk31, _showJt9, _showJt65}) {
        if (!box->isChecked()) hidden << box->text();
    }
    _hint->setText((hidden.isEmpty() ? QString("All modes shown") : "Hidden: " + hidden.join(", ")) + " - right-click for options");
    for (int r = 0; r < _table->rowCount(); ++r) {
        const QString mode = _table->item(r, kColMode)->text();
        const bool show = tabledata::DecodeMatches(mode, {_showFt8->isChecked(), _showFt4->isChecked(), _showWspr->isChecked(), _showJtty->isChecked(), _showCw->isChecked(), _showJt9->isChecked(), _showJt65->isChecked(), _showRtty->isChecked(), _showPsk31->isChecked()});
        _table->setRowHidden(r, !show);
    }
}

// Newest decodes are drawn in the accent colour with a pulsing background that fades over a few seconds, so a fresh spot catches the
// eye without the operator watching the list. Only touches the newest rows (they are at the end), and stops its timer when none are fresh.
void DigitalDecodesWindow::PulseFreshRows() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    bool anyFresh = false;
    for (int r = _table->rowCount() - 1; r >= 0; --r) {
        QTableWidgetItem* first = _table->item(r, kColUtc);
        if (!first) continue;
        const qint64 born = first->data(kBirthRole).toLongLong();
        const qint64 age = born > 0 ? now - born : kPulseMs + 1;
        const bool fresh = age <= kPulseMs;
        if (!fresh && born == 0 && _sortColumn < 0) break; // in arrival order everything above is older; a sorted table has to be scanned in full
        QBrush background; // default (no brush) once settled
        QBrush foreground;
        if (fresh) {
            anyFresh = true;
            PulseBrushes(age, background, foreground);
        }
        for (int c = 0; c < kColCount; ++c) {
            if (QTableWidgetItem* item = _table->item(r, c)) {
                item->setBackground(background);
                item->setForeground(foreground);
            }
        }
        if (!fresh) {
            first->setData(kBirthRole, 0); // settled: do not touch it again
        }
    }
    if (!anyFresh && _pulseTimer) _pulseTimer->stop();
}

void DigitalDecodesWindow::ClearAll() {
    _table->setRowCount(0);
    _mainWindow->ClearDigitalDecodeHistory();
}

} // namespace hl2::gui
