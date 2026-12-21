#include "tx_log_window.hpp"
#include "window_options_menu.hpp"
#include <QMenu>

#include <QCloseEvent>
#include <QDateTime>
#include <QDesktopServices>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTimeZone>
#include <QUrl>
#include <QVBoxLayout>

#include "table_look_board.hpp"
#include "theme.hpp"
#include "tx_log.hpp"
#include "window_placement.hpp"

namespace hl2::gui {

TxLogWindow::TxLogWindow(QWidget* parent) : QMainWindow(parent) {
    EnableWindowOptionsMenu(this, {false, {}, {}, true, {}, {}, [this](QMenu& menu) { if (_lookBoard) _lookBoard->AddLookMenu(menu); }});   // right-click: Settings and close, and the look
    OfferHudInOptionsMenu(this, "txlog");
    setWindowTitle("Transmission One SDR TX Log");
    MarkAsPanel(this);   // floating panels follow RX1's accent colour (see theme.hpp)
    setStyleSheet(PanelStyleSheet());
    resize(640, 360);

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);

    _note = new QLabel(central);
    _note->setWordWrap(true);
    layout->addWidget(_note);

    _table = new QTableWidget(0, 7, central);
    _table->setHorizontalHeaderLabels({"Band", "Samples (s)", "Avg W", "Peak W", "Avg SWR", "Peak SWR", "Last used (UTC)"});
    _table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _table->setSelectionBehavior(QAbstractItemView::SelectRows);
    _table->verticalHeader()->setVisible(false);
    _table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    _table->horizontalHeader()->setSectionResizeMode(6, QHeaderView::ResizeToContents);   // the date must not be cut off
    layout->addWidget(_table, 1);
    TableLookSpec lookSpec;   // the drawn looks: one card per band, the peak power as the bar and a high SWR in amber and red
    lookSpec.settingsKey = "txLogWindow/look";
    lookSpec.title = 0;
    lookSpec.subtitle = {6};
    lookSpec.details = {1, 2, 4, 5};
    lookSpec.meter = 3;
    lookSpec.levelColumn = 5;   // the bar is amber from a peak SWR of 2 and red from 3
    lookSpec.levelWarn = 2.0;
    lookSpec.levelBad = 3.0;
    lookSpec.emptyText = "Nothing logged yet. One line is added for every second you transmit with forward power.";
    _lookBoard = AttachTableLooks(_table, layout, lookSpec);

    auto* row = new QHBoxLayout();
    auto* refresh = new QPushButton("Refresh", central);
    connect(refresh, &QPushButton::clicked, this, [this] { Refresh(); });
    auto* openFolder = new QPushButton("Open folder", central);
    connect(openFolder, &QPushButton::clicked, this, [] { QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(TxLogPath()).absolutePath())); });
    auto* clear = new QPushButton("Clear log...", central);
    connect(clear, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, "TX Log", "Delete the whole transmit log?") != QMessageBox::Yes) return;
        CloseTxLog();   // an open file cannot be deleted on Windows
        QFile::remove(TxLogPath());
        Refresh();
    });
    row->addWidget(refresh);
    row->addWidget(openFolder);
    row->addWidget(clear);
    row->addStretch(1);
    layout->addLayout(row);
    setCentralWidget(central);

    QSettings settings;
    if (settings.contains("txLogWindow/geometry")) restoreGeometry(settings.value("txLogWindow/geometry").toByteArray());
    KeepOnAScreen(this);
}

void TxLogWindow::Refresh() {
    const auto samples = LoadTxLog();
    const auto rows = SummariseTxLog(samples);
    _note->setText(samples.empty()
                       ? "Nothing logged yet. One line is added for every second you transmit with forward power."
                       : QString("%1 transmit samples in the log. Seconds with almost no forward power are left out of the averages.").arg(samples.size()));
    _table->setRowCount(static_cast<int>(rows.size()));
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        const TxLogBandRow& r = rows[static_cast<size_t>(i)];
        const QStringList cells = {QString::fromStdString(r.band), QString::number(r.samples), QString::number(r.avgWatts, 'f', 1),
                                   QString::number(r.maxWatts, 'f', 1), QString::number(r.avgSwr, 'f', 2), QString::number(r.maxSwr, 'f', 2),
                                   QDateTime::fromMSecsSinceEpoch(r.lastEpochMs, QTimeZone::UTC).toString("yyyy-MM-dd HH:mm")};
        for (int c = 0; c < cells.size(); ++c) {
            auto* item = new QTableWidgetItem(cells[c]);
            if (c > 0) item->setTextAlignment(Qt::AlignCenter);
            if (c == 5 && r.maxSwr >= 3.0) item->setForeground(QColor("#d9483b"));   // a high peak SWR stands out
            _table->setItem(i, c, item);
        }
    }
}

void TxLogWindow::showEvent(QShowEvent* event) {
    QMainWindow::showEvent(event);
    Refresh();
}

void TxLogWindow::closeEvent(QCloseEvent* event) {
    QSettings().setValue("txLogWindow/geometry", saveGeometry());
    event->ignore();
    hide();
}

} // namespace hl2::gui
