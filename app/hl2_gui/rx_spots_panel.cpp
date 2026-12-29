#include "rx_spots_panel.hpp"
#include "rotator_pointing.hpp"
#include "contact_time.hpp"

#include <algorithm>

#include <QAbstractItemView>
#include <QDateTime>
#include <QTimer>
#include <QHeaderView>
#include <QLabel>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

#include "dx_cluster_panel.hpp"
#include "dx_board.hpp"
#include "table_data.hpp"
#include "hl2/logbook/dxcc_lookup.hpp"
#include "main_window.hpp"
#include "pulse_highlight.hpp"

using namespace hl2::dxcluster;

namespace hl2::gui {

namespace {
QTableWidgetItem* MakeReadOnlyItem(const QString& text) {
    auto* item = new QTableWidgetItem(text);
    item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    return item;
}

// Numeric sort for the Freq column, 2026-09-28 (user: "can you add a sort
// filter for freq / mode / time") - a plain QTableWidgetItem sorts by its
// DISPLAYED TEXT (alphabetic), which would put "14.230" before "7.074"
// (lexicographic: '1' < '7'). This overrides operator< to compare the
// real numeric value instead, same idiom Qt's own docs recommend for a
// sortable numeric column. Time/Mode need no such override - Time's own
// displayed "HH:MM" text (Rebuild's own timeDisplay) is fixed-width and
// zero-padded, so it already sorts correctly as plain text (the colon
// sits at the same position in every value), and Mode is a short
// alphabetic code with no meaningful non-alphabetic order.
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

RxSpotsPanel::RxSpotsPanel(MainWindow* mainWindow, bool isRx2, QWidget* parent)
    : QWidget(parent), _mainWindow(mainWindow), _isRx2(isRx2) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);

    _filterLabel = new QLabel(this);
    _filterLabel->setObjectName("captionLabel");
    _filterLabel->setWordWrap(true);
    _filterLabel->setVisible(false);
    layout->addWidget(_filterLabel);

    _table = new QTableWidget(this);
    _table->setColumnCount(7);
    _table->setHorizontalHeaderLabels({"Time", "Call", "Country", "Freq", "Mode", "Spotter", "Their time"});
    _table->horizontalHeader()->moveSection(6, 2);   // shown beside the call
    _table->horizontalHeaderItem(6)->setToolTip("The local time where the spotted station is. ~ is an estimate; a range means a large country. Grey line: dawn or dusk there, when long paths are often at their best.");
    _table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _table->setSelectionBehavior(QAbstractItemView::SelectRows);
    _table->setSelectionMode(QAbstractItemView::SingleSelection);
    _table->verticalHeader()->setVisible(false);
    _table->horizontalHeader()->setStretchLastSection(true);
    // Sortable columns, 2026-09-28 (user: "can you add a sort filter for
    // freq / mode / time") - setSortingEnabled makes every column header
    // clickable (ascending/descending toggle, standard Qt indicator
    // arrow); Rebuild's own setSortingEnabled(false)/(true) bracket around
    // populating rows keeps mid-populate resorts from scrambling row/item
    // pairing while it builds. OnCellDoubleClicked no longer assumes
    // visual row order matches _displayedSpots order (see its own
    // remarks) - a real bug this sort feature would otherwise introduce.
    _table->setSortingEnabled(true);
    _table->setItemDelegate(new PulseRowDelegate(_table));
    connect(_table, &QTableWidget::cellDoubleClicked, this, &RxSpotsPanel::OnCellDoubleClicked);
    AttachPointAntennaMenu(_table, [this](int row) {
        PointSpec spec;
        const QTableWidgetItem* first = _table->item(row, 0);   // carries which spot this row is, however the table is sorted
        const int index = first ? first->data(Qt::UserRole).toInt() : -1;
        if (index >= 0 && index < static_cast<int>(_displayedSpots.size())) {
            spec.call = QString::fromStdString(_displayedSpots[static_cast<size_t>(index)].dx);
            spec.band = QString::fromStdString(_displayedSpots[static_cast<size_t>(index)].band);
        }
        return spec;
    });
    layout->addWidget(_table);
    SetDxBoardHooks(mainWindow->MakeDxHooks());
    _board = new DxBoard(isRx2 ? 2 : 1, this);
    layout->addWidget(_board, 1);
    ApplyLook();

    _pulseTimer = new QTimer(this);
    _pulseTimer->setInterval(60);
    connect(_pulseTimer, &QTimer::timeout, this, [this] { PulseFreshRows(); });

    // The receiver's band is also asked for here (2026-11-28, user: the lists showed every band). It used to arrive only when
    // something retuned that receiver through one of a few paths, so the RX2 list could show every band until then.
    auto* bandTimer = new QTimer(this);
    connect(bandTimer, &QTimer::timeout, this, [this] { FollowReceiverBand(); });
    bandTimer->start(500);
}

void RxSpotsPanel::ApplyLook() {
    const bool classic = SavedDxLook() == DxLook::Classic;
    _table->setVisible(classic);
    _board->setVisible(!classic);
    // The drawn layouts say for themselves when the logbook filter is on.
    _filterLabel->setVisible(classic && !_filterLabel->text().isEmpty());
    _board->update();
    PulseFreshRows();   // the table takes a newly chosen text colour straight away
}

void RxSpotsPanel::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    ApplyLook();   // it may have been changed on the HUD
}

void RxSpotsPanel::SetDxClusterPanel(DxClusterPanel* panel) {
    if (_dxClusterPanel == panel) return;
    _dxClusterPanel = panel;
    if (_dxClusterPanel) connect(_dxClusterPanel, &DxClusterPanel::SpotsChanged, this, &RxSpotsPanel::Rebuild);
    const std::string band = _mainWindow->ReceiverBand(_isRx2 ? 2 : 1);
    if (!band.empty()) _tunedBand = band;
    Rebuild();
}

void RxSpotsPanel::FollowReceiverBand() {
    const std::string band = _mainWindow->ReceiverBand(_isRx2 ? 2 : 1);
    if (!band.empty()) SetTunedBand(band);
}

void RxSpotsPanel::SetTunedBand(const std::string& band) {
    if (_tunedBand == band) return;
    _tunedBand = band;
    Rebuild();
}

void RxSpotsPanel::Rebuild() {
    _displayedSpots.clear();
    _table->setRowCount(0);
    if (!_dxClusterPanel) return;

    // The band, mode and call filters of the logbook's DX cluster apply to this list and to what is read out (2026-11-28).
    const tabledata::DxFilter filter = _dxClusterPanel->CurrentFilter();
    const QString filterText = tabledata::DxFilterSummary(filter);
    _filterLabel->setText(filterText.isEmpty() ? QString() : "Logbook filter on: " + filterText);
    _filterLabel->setVisible(!filterText.isEmpty() && SavedDxLook() == DxLook::Classic);
    // Nothing is read out for receiver 2 while it is switched off.
    const bool receiverOn = !_isRx2 || _mainWindow->Rx2SwitchedOn();

    // Which spots are new since the last rebuild: checked over every spot, not just this band's, so tuning to another band does not make
    // spots that were already known pulse. The very first rebuild only records what is there.
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    auto keyOf = [](const Spot& spot) {
        return spot.dx + "|" + std::to_string(static_cast<long long>(spot.freqKhz * 10.0)) + "|" + spot.time + "|" + spot.spotter;
    };
    for (const auto& spot : _dxClusterPanel->CurrentSpots()) {
        const std::string key = keyOf(spot);
        if (_knownSpotKeys.insert(key).second && _seeded) {
            _spotBirths[key] = nowMs;
            // A spot on this receiver's band: announce it by voice if that is switched on (Settings > Receive > RX > Spot Announcements).
            // Only recent ones: a refresh can bring in older spots, and those are not read out.
            if (receiverOn && tabledata::DxSpotMatches(spot, filter) &&
                SpotParser::AgeMinutes(spot.time, std::chrono::system_clock::now()) <= 5 &&
                (_tunedBand.empty() || QString::fromStdString(spot.band).toUpper() == QString::fromStdString(_tunedBand).toUpper())) {
                _mainWindow->AnnounceNewSpot(QString::fromStdString(spot.dx), spot.freqKhz, QString::fromStdString(spot.mode), QString::fromStdString(spot.spotter), QString::fromStdString(spot.band));
            }
        }
    }
    _seeded = true;
    if (_knownSpotKeys.size() > 20000) { // bound the memory of a very long session: keep only what is current
        _knownSpotKeys.clear();
        for (const auto& spot : _dxClusterPanel->CurrentSpots()) _knownSpotKeys.insert(keyOf(spot));
    }

    // CurrentSpots() is already newest-first (see its own header remarks)
    // - filtering in place preserves that order, no re-sort needed.
    for (const auto& spot : _dxClusterPanel->CurrentSpots()) {
        if (!_tunedBand.empty() && QString::fromStdString(spot.band).toUpper() != QString::fromStdString(_tunedBand).toUpper()) continue;
        if (!tabledata::DxSpotMatches(spot, filter)) continue;
        _displayedSpots.push_back(spot);
    }

    // Sorting disabled while populating, 2026-09-28 - setSortingEnabled(true)
    // (constructor) makes QTableWidget re-sort after EVERY setItem call
    // otherwise, which is both wasteful (one sort per cell, not per row)
    // and unsafe here (a row is only fully identifiable once all its
    // columns AND its UserRole index below are in place).
    _table->setSortingEnabled(false);
    bool anyCountry = false;
    _table->setRowCount(static_cast<int>(_displayedSpots.size()));
    for (int row = 0; row < static_cast<int>(_displayedSpots.size()); row++) {
        const Spot& spot = _displayedSpots[static_cast<size_t>(row)];
        // HH:MM, matching DxClusterPanel's own identical real-time-display
        // formatting (dx_cluster_panel.cpp) - was the raw "HHMM" cluster
        // wire format (2026-09-28 user: "also format the time correctly").
        QString timeDisplay = spot.time.size() == 4
            ? QString("%1:%2").arg(QString::fromStdString(spot.time.substr(0, 2)), QString::fromStdString(spot.time.substr(2, 2)))
            : QString::fromUtf8("—");
        auto* timeItem = MakeReadOnlyItem(timeDisplay);
        // Stable identifier, 2026-09-28 - which _displayedSpots entry this
        // ROW actually is, independent of wherever the sort puts it
        // visually. OnCellDoubleClicked reads this back instead of
        // assuming its own `row` parameter is a _displayedSpots index.
        timeItem->setData(Qt::UserRole, row);
        _table->setItem(row, 0, timeItem);
        _table->setItem(row, 1, MakeReadOnlyItem(QString::fromStdString(spot.dx)));
        // Country for the call sign prefix, 11m CB spots only (user, 2026-10-15); ham spots leave it empty.
        const bool isCb = QString::fromStdString(spot.band).toUpper() == "11M";
        anyCountry = anyCountry || isCb;
        const auto country = isCb ? hl2::logbook::LookupCountry(spot.dx, std::optional<std::string>("11M")) : std::nullopt;
        _table->setItem(row, 2, MakeReadOnlyItem(country ? QString::fromStdString(*country) : QString()));
        double freqMhz = spot.freqKhz / 1000.0;
        _table->setItem(row, 3, new NumericItem(QString::number(freqMhz, 'f', 3), freqMhz));
        _table->setItem(row, 4, MakeReadOnlyItem(QString::fromStdString(spot.mode)));
        _table->setItem(row, 5, MakeReadOnlyItem(QString::fromStdString(spot.spotter)));
        _table->setItem(row, 6, MakeReadOnlyItem(ShortContactTime(QString::fromStdString(spot.dx), QString::fromStdString(spot.band),
                                                                  QDateTime::currentDateTimeUtc())));
    }
    _table->setSortingEnabled(true);
    _table->setColumnHidden(2, !anyCountry); // Country column only shows while 11m CB spots are listed
    _table->resizeColumnsToContents();
    // Extra breathing room between Call and Freq, 2026-09-28 (user: "give
    // a little more horizontal space between the call and freq tab") -
    // resizeColumnsToContents packs every column tight against its own
    // widest cell, which read as Call and Freq running together. Padding
    // the Call column's own width is simpler than a spacer column/custom
    // delegate for a one-column gap like this.
    _table->setColumnWidth(1, _table->columnWidth(1) + 24);
    for (auto it = _spotBirths.begin(); it != _spotBirths.end();) {
        it = (nowMs - it->second > kPulseMs) ? _spotBirths.erase(it) : std::next(it);
    }
    PulseFreshRows();
    if (!_spotBirths.empty() && _pulseTimer && !_pulseTimer->isActive()) _pulseTimer->start();
}

// New spots (just arrived from the cluster) are drawn in this receiver's accent colour with a pulsing background that fades over a few
// seconds, then settle to normal. The colours are the ones selected for the meters.
void RxSpotsPanel::PulseFreshRows() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    auto keyOf = [](const Spot& spot) {
        return spot.dx + "|" + std::to_string(static_cast<long long>(spot.freqKhz * 10.0)) + "|" + spot.time + "|" + spot.spotter;
    };
    bool anyFresh = false;
    for (int row = 0; row < _table->rowCount(); ++row) {
        QTableWidgetItem* first = _table->item(row, 0);
        if (!first) continue;
        const size_t index = static_cast<size_t>(first->data(Qt::UserRole).toInt());
        QBrush background;
        QBrush foreground;
        if (DxColourChosen(DxColour::Spot)) foreground = SavedDxColour(DxColour::Spot);
        if (index < _displayedSpots.size()) {
            const auto it = _spotBirths.find(keyOf(_displayedSpots[index]));
            if (it != _spotBirths.end() && PulseBrushes(now - it->second, background, foreground)) anyFresh = true;
        }
        for (int column = 0; column < _table->columnCount(); ++column) {
            if (QTableWidgetItem* item = _table->item(row, column)) {
                item->setBackground(background);
                item->setForeground(foreground);
            }
        }
    }
    if (!anyFresh && _pulseTimer) _pulseTimer->stop();
}

void RxSpotsPanel::OnCellDoubleClicked(int row, int /*column*/) {
    if (row < 0 || !_mainWindow) return;
    // Real spot identity comes from column 0's own UserRole data, NOT the
    // visual `row` parameter directly - sorting (see this class's own
    // constructor remarks) can put any _displayedSpots entry at any
    // visual row, so `row` alone no longer indexes _displayedSpots
    // correctly once the operator has sorted by a column.
    auto* timeItem = _table->item(row, 0);
    if (!timeItem) return;
    int spotIndex = timeItem->data(Qt::UserRole).toInt();
    if (spotIndex < 0 || spotIndex >= static_cast<int>(_displayedSpots.size())) return;
    const Spot& spot = _displayedSpots[static_cast<size_t>(spotIndex)];
    QString mode = QString::fromStdString(spot.mode);
    if (_isRx2) {
        _mainWindow->TuneRx2ToSpot(spot.freqKhz, mode);
    } else {
        _mainWindow->TuneRx1ToSpot(spot.freqKhz, mode);
        _mainWindow->PrefillLogbookForSpot(spot.dx);
    }
}

} // namespace hl2::gui
