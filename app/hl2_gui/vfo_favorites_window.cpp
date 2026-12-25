#include "vfo_favorites_window.hpp"
#include "window_options_menu.hpp"

#include <QCloseEvent>
#include <algorithm>
#include <array>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QMessageBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeySequence>
#include <QPushButton>
#include <QSettings>
#include <QShortcut>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <QWidget>

#include "auto_height_window.hpp"
#include "main_window.hpp"
#include "table_look_board.hpp"
#include "theme.hpp"
#include <QMenu>
#include "vfo_favorites.hpp"
#include "window_placement.hpp"

namespace hl2::gui {

VfoFavoritesWindow::VfoFavoritesWindow(MainWindow* mainWindow, QWidget* parent)
    : QMainWindow(parent), _mainWindow(mainWindow) {
    EnableWindowOptionsMenu(this, {true, {}, {}, true, {}, {}, [this](QMenu& menu) { if (_lookBoard) _lookBoard->AddLookMenu(menu); }});   // right-click: this window's tick boxes and drop-downs, and the look
    OfferHudInOptionsMenu(this, "favorites");
    BuildUi();

    // Freely resizable (2026-10-10, user: "make the frame resizable and add a vertical scroll bar"): size and position are saved as they are,
    // instead of the old fitted-to-content height.
    QSettings settings;
    if (settings.contains("vfoFavoritesWindow/geometry")) restoreGeometry(settings.value("vfoFavoritesWindow/geometry").toByteArray());
    KeepOnAScreen(this);
}

void VfoFavoritesWindow::closeEvent(QCloseEvent* event) {
    QSettings().setValue("vfoFavoritesWindow/geometry", saveGeometry());
    // "shown" persisted in MainWindow's own destructor, not here - see its
    // own remarks (this closeEvent also fires on whole-app quit, not just
    // a user closing this one window).
    event->ignore();
    hide();
}

void VfoFavoritesWindow::BuildUi() {
    setWindowTitle("Transmission One SDR VFO Favorites");
    MarkAsPanel(this);   // floating panels follow RX1's accent colour (see theme.hpp)
    setStyleSheet(PanelStyleSheet());
    resize(620, 560);

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);

    // Manual entry (2026-10-10, user: "make this a manual entry mode only for now... frequency, mode, notes... clickable so when
    // clicked on the radio tunes to the frequency and band"). Type a frequency in MHz, pick a mode and add notes; click a row to tune
    // the radio to it (the band selector follows the frequency by itself). Double-click a cell (or press F2) to edit it.
    // One-click add: stores what the radio is on now (frequency and mode) in the first empty row. Notes can be typed afterwards.
    auto* addCurrentButton = new QPushButton("Add current frequency and mode", central);
    connect(addCurrentButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow, this] {
        const auto& favorites = mw->VfoFavoritesSlots();
        int slot = -1;
        for (int i = 0; i < VfoFavorites::SlotCount; ++i) {
            if (favorites[i].FrequencyMhz <= 0.0) { slot = i; break; }
        }
        if (slot < 0) {
            QMessageBox::information(this, "VFO Favorites", "All 18 favourites are in use. Empty a Frequency cell to free a row.");
            return;
        }
        mw->SaveVfoFavorite(slot);   // does nothing if the VFO frequency can't be read
        if (mw->_vfoFavoritesTable) {
            int row = slot;
            for (int i = 0; i < VfoFavorites::SlotCount; ++i) {
                if (mw->_vfoFavoritesRowSlot[i] == slot) { row = i; break; }
            }
            mw->_vfoFavoritesTable->selectRow(row);
            mw->_vfoFavoritesTable->scrollToItem(mw->_vfoFavoritesTable->item(row, 0));
        }
    });
    auto* deleteButton = new QPushButton("Delete selected", central);
    auto* buttonRow = new QHBoxLayout();
    MoveToOptionsMenu(addCurrentButton);
    buttonRow->addWidget(deleteButton);
    auto* scanButton = new QPushButton("Scan", central);
    scanButton->setCheckable(true);
    _mainWindow->_vfoScanButton = scanButton;
    connect(scanButton, &QPushButton::toggled, _mainWindow, [mw = _mainWindow](bool on) {
        if (on) mw->StartVfoFavoriteScan();
        else mw->StopVfoFavoriteScan("VFO scan stopped.");
    });
    auto* thresholdLabel = new QLabel("Stop above", central);
    auto* thresholdSpin = new QDoubleSpinBox(central);
    thresholdSpin->setRange(-140.0, -20.0);
    thresholdSpin->setDecimals(0);
    thresholdSpin->setSuffix(" dBm");
    thresholdSpin->setValue(QSettings().value("vfoFavorites/scanThresholdDbm", -85.0).toDouble());
    connect(thresholdSpin, &QDoubleSpinBox::valueChanged, this, [mw = _mainWindow](double v) { QSettings().setValue("vfoFavorites/scanThresholdDbm", v); mw->_vfoScanThresholdDbm = v; });
    auto* holdLabel = new QLabel("Wait", central);
    auto* holdSpin = new QDoubleSpinBox(central);
    holdSpin->setRange(1.0, 30.0);
    holdSpin->setDecimals(0);
    holdSpin->setSuffix(" s");
    holdSpin->setValue(QSettings().value("vfoFavorites/scanHoldSeconds", 4.0).toDouble());
    connect(holdSpin, &QDoubleSpinBox::valueChanged, this, [mw = _mainWindow](double v) { QSettings().setValue("vfoFavorites/scanHoldSeconds", v); mw->_vfoScanHoldSeconds = v; });
    buttonRow->addWidget(scanButton);
    buttonRow->addWidget(thresholdLabel);
    buttonRow->addWidget(thresholdSpin);
    buttonRow->addWidget(holdLabel);
    buttonRow->addWidget(holdSpin);
    auto* nextButton = new QPushButton("Next", central);
    nextButton->setToolTip("While scanning: leave this frequency and carry on.");
    connect(nextButton, &QPushButton::clicked, _mainWindow, [mw = _mainWindow] { mw->_vfoScanSkip = true; });
    auto* moveOnCheck = new QCheckBox("Move on after Wait", central);
    moveOnCheck->setChecked(QSettings().value("vfoFavorites/scanMoveOn", true).toBool());
    moveOnCheck->setToolTip("Ticked: the scan stays on a signal for the Wait time, then carries on. Unticked: it stays as long as the signal is there.");
    connect(moveOnCheck, &QCheckBox::toggled, _mainWindow, [mw = _mainWindow](bool on) {
        QSettings().setValue("vfoFavorites/scanMoveOn", on);
        mw->_vfoScanMoveOn = on;
    });
    buttonRow->addWidget(moveOnCheck);
    buttonRow->addWidget(nextButton);
    buttonRow->addStretch(1);
    buttonRow->addWidget(new QLabel("Right-click to add", central));
    layout->addLayout(buttonRow);

    // Range scan (2026-12-22): steps from one frequency to another, stopping on a signal as the favourites scan does.
    auto* rangeRow = new QHBoxLayout();
    const auto rangeSpin = [central](const char* key, double standard, int decimals, double low, double high, const QString& suffix) {
        auto* spin = new QDoubleSpinBox(central);
        spin->setRange(low, high);
        spin->setDecimals(decimals);
        spin->setSuffix(suffix);
        spin->setValue(QSettings().value(key, standard).toDouble());
        QObject::connect(spin, &QDoubleSpinBox::valueChanged, spin, [key](double v) { QSettings().setValue(key, v); });
        return spin;
    };
    auto* fromSpin = rangeSpin("rangeScan/fromMhz", 145.0, 5, 0.1, 2000.0, " MHz");
    auto* toSpin = rangeSpin("rangeScan/toMhz", 146.0, 5, 0.1, 2000.0, " MHz");
    auto* stepSpin = rangeSpin("rangeScan/stepKhz", 12.5, 3, 0.1, 1000.0, " kHz");
    fromSpin->setToolTip("The frequency the range scan starts at.");
    toSpin->setToolTip("The frequency the range scan stops at. It must be above \"From\".");
    stepSpin->setToolTip("How far the range scan moves each step.");
    auto* preset = new QComboBox(central);
    preset->setToolTip("Fills in the range and step for a common band. Set the mode yourself (shown in brackets). Check your own band plan.");
    preset->addItem("Choose a band...");
    const struct { const char* name; double from, to, step; } bands[] = {
        {"Airband (AM)", 118.0, 137.0, 25.0},        {"2 m amateur (FM)", 144.0, 146.0, 12.5},  {"Marine VHF (FM)", 156.0, 162.05, 25.0},
        {"PMR446 (FM)", 446.00625, 446.19375, 12.5}, {"70 cm amateur (FM)", 430.0, 440.0, 25.0}, {"Broadcast radio (WFM)", 87.5, 108.0, 100.0}};
    for (const auto& b : bands) preset->addItem(b.name, QVariantList{b.from, b.to, b.step});
    connect(preset, QOverload<int>::of(&QComboBox::activated), central, [preset, fromSpin, toSpin, stepSpin](int index) {
        const QVariantList v = preset->itemData(index).toList();
        if (v.size() != 3) return;
        fromSpin->setValue(v[0].toDouble());
        toSpin->setValue(v[1].toDouble());
        stepSpin->setValue(v[2].toDouble());
    });
    auto* rangeButton = new QPushButton("Scan range", central);
    rangeButton->setCheckable(true);
    rangeButton->setToolTip("Steps RX1 through the range and waits on any signal stronger than \"Stop above\".");
    _mainWindow->_rangeScanButton = rangeButton;
    connect(rangeButton, &QPushButton::toggled, _mainWindow, [mw = _mainWindow, fromSpin, toSpin, stepSpin](bool on) {
        if (on) mw->StartRangeScan(fromSpin->value(), toSpin->value(), stepSpin->value());
        else mw->StopVfoFavoriteScan("Range scan stopped.");
    });
    auto* addRange = new QPushButton("Add range to list", central);
    addRange->setToolTip("Puts From, To, Step and the current RX1 mode in the favourites list. Click that row to scan it, and again to stop.");
    connect(addRange, &QPushButton::clicked, central, [mw = _mainWindow, central, fromSpin, toSpin, stepSpin] {
        if (!mw->AddVfoFavoriteRange(fromSpin->value(), toSpin->value(), stepSpin->value()))
            QMessageBox::information(central, "VFO Favorites", "Not added: \"To\" must be above \"From\", and one row in the list must be free.");
    });
    rangeRow->addWidget(rangeButton);
    rangeRow->addWidget(preset);
    rangeRow->addWidget(addRange);
    rangeRow->addWidget(new QLabel("From", central));
    rangeRow->addWidget(fromSpin);
    rangeRow->addWidget(new QLabel("To", central));
    rangeRow->addWidget(toSpin);
    rangeRow->addWidget(new QLabel("Step", central));
    rangeRow->addWidget(stepSpin);
    rangeRow->addStretch(1);
    layout->addLayout(rangeRow);

    auto* table = new QTableWidget(VfoFavorites::SlotCount, 3, central);
    _mainWindow->_vfoFavoritesTable = table;
    table->setHorizontalHeaderLabels({"Frequency (MHz)", "Mode", "Notes"});
    table->verticalHeader()->setVisible(true);   // the row number is the hotkey number
    table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);   // the 18 rows scroll when the window is made shorter
    table->setMinimumHeight(150);
    table->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    for (int i = 0; i < VfoFavorites::SlotCount; ++i) _mainWindow->_vfoFavoritesRowSlot[i] = i;
    for (int row = 0; row < VfoFavorites::SlotCount; row++) {
        table->setRowHeight(row, 30);
        table->setItem(row, 0, new QTableWidgetItem());
        table->setItem(row, 2, new QTableWidgetItem());

        auto* modeCombo = new QComboBox(table);
        for (auto [name, mode] : {std::pair{"LSB", hl2::wdsp::RxMode::Lsb}, std::pair{"USB", hl2::wdsp::RxMode::Usb},
                                  std::pair{"AM", hl2::wdsp::RxMode::Am}, std::pair{"FM", hl2::wdsp::RxMode::Fm},
                                  std::pair{"CW-L", hl2::wdsp::RxMode::CwL}, std::pair{"CW-U", hl2::wdsp::RxMode::CwU},
                                  std::pair{"DIGU", hl2::wdsp::RxMode::DigU}, std::pair{"DIGL", hl2::wdsp::RxMode::DigL},
                                  std::pair{"SAM", hl2::wdsp::RxMode::Sam}, std::pair{"DSB", hl2::wdsp::RxMode::Dsb},
                                  std::pair{"WFM", hl2::wdsp::RxMode::Wbfm}}) {
            modeCombo->addItem(name, static_cast<int>(mode));
        }
        connect(modeCombo, &QComboBox::currentIndexChanged, _mainWindow,
                [mw = _mainWindow, row, modeCombo](int) { mw->SetVfoFavoriteMode(mw->_vfoFavoritesRowSlot[row], modeCombo->currentData().toInt()); });
        table->setCellWidget(row, 1, modeCombo);

        _mainWindow->RefreshVfoFavoriteRow(row);

        // Hotkeys - Ctrl+Alt+1..9
        // for slots 1-9, Ctrl+Alt+Shift+1..9 for slots 10-18.
        // Application-wide (parented to _mainWindow, not this window) so
        // they keep working regardless of whether this window is open -
        // same "works regardless of what has focus" behavior as before.
        if (row < 9) {
            auto* shortcut = new QShortcut(QKeySequence(QString("Ctrl+Alt+%1").arg(row + 1)), _mainWindow);
            connect(shortcut, &QShortcut::activated, _mainWindow, [mw = _mainWindow, row] { mw->TuneVfoFavorite(row); });
            _mainWindow->_vfoFavoriteShortcuts.push_back(shortcut);
        } else {
            auto* shortcut = new QShortcut(QKeySequence(QString("Ctrl+Alt+Shift+%1").arg(row - 9 + 1)), _mainWindow);
            connect(shortcut, &QShortcut::activated, _mainWindow, [mw = _mainWindow, row] { mw->TuneVfoFavorite(row); });
            _mainWindow->_vfoFavoriteShortcuts.push_back(shortcut);
        }
    }
    {   // the drawn looks: a click tunes, as in the table; frequencies and notes are edited in the Classic table
        TableLookSpec lookSpec;
        lookSpec.settingsKey = "vfoFavoritesWindow/look";
        lookSpec.title = 0;
        lookSpec.subtitle = {1, 2};
        lookSpec.numberRows = true;
        lookSpec.skipEmptyTitle = true;
        lookSpec.clickEmits = true;
        lookSpec.emptyText = "No favourites yet. Right-click the radio's frequency to add one.";
        _lookBoard = AttachTableLooks(table, layout, lookSpec);
    }
    // A finished edit is saved at once. A frequency that is not a number is put back to what it was.
    connect(table, &QTableWidget::itemChanged, _mainWindow, [mw = _mainWindow](QTableWidgetItem* item) {
        if (item->column() == 0) {
            const int slot = mw->_vfoFavoritesRowSlot[item->row()];
            mw->SetVfoFavoriteFrequency(slot, item->text());
            mw->RefreshVfoFavoriteRow(slot);   // shows the cleaned-up value and the mode chosen for a new entry (or puts a bad entry back)
        } else if (item->column() == 2) {
            mw->SetVfoFavoriteNotes(mw->_vfoFavoritesRowSlot[item->row()], item->text());
        }
    });
    // Click a favourite to tune to it (the Mode box is a control of its own, so changing a mode does not tune).
    connect(table, &QTableWidget::cellClicked, _mainWindow, [mw = _mainWindow](int row, int) { mw->TuneVfoFavorite(mw->_vfoFavoritesRowSlot[row]); });
    // Delete a favourite (button or the Delete key): asks first, since the row's notes go with it.
    auto deleteSelected = [mw = _mainWindow, table, this] {
        const int row = table->currentRow();
        if (row < 0 || row >= VfoFavorites::SlotCount) {
            QMessageBox::information(this, "VFO Favorites", "Click a favourite first, then delete it.");
            return;
        }
        const int slot = mw->_vfoFavoritesRowSlot[row];
        const auto& fav = mw->VfoFavoritesSlots()[slot];
        if (fav.FrequencyMhz <= 0.0 && fav.Notes.isEmpty()) return;   // already empty
        if (QMessageBox::question(this, "VFO Favorites", QString("Delete favourite %1?").arg(slot + 1)) == QMessageBox::Yes) mw->ClearVfoFavorite(slot);
    };
    connect(deleteButton, &QPushButton::clicked, this, deleteSelected);
    auto* deleteKey = new QShortcut(QKeySequence(Qt::Key_Delete), table, nullptr, nullptr, Qt::WidgetShortcut);
    connect(deleteKey, &QShortcut::activated, this, deleteSelected);
    // Click Frequency or Mode to sort the list by it (click again to reverse). A whole row moves together, notes included. Empty favourites always stay at the bottom. This only changes
    // what is shown where: each row still belongs to its favourite number, so the hotkeys (and the numbers down the left) keep their meaning.
    table->horizontalHeader()->setSectionsClickable(true);
    connect(table->horizontalHeader(), &QHeaderView::sectionClicked, _mainWindow, [mw = _mainWindow, table](int column) {
        if (column > 1) return;   // only Frequency and Mode sort; Notes simply travel with their row
        auto* header = table->horizontalHeader();
        const Qt::SortOrder order = (header->sortIndicatorSection() == column && header->isSortIndicatorShown() && header->sortIndicatorOrder() == Qt::AscendingOrder)
                                        ? Qt::DescendingOrder : Qt::AscendingOrder;
        header->setSortIndicator(column, order);
        header->setSortIndicatorShown(true);
        const auto& favorites = mw->VfoFavoritesSlots();
        auto* anyCombo = qobject_cast<QComboBox*>(table->cellWidget(0, 1));
        auto modeText = [anyCombo](const VfoFavoriteSlot& f) {
            const int index = anyCombo ? anyCombo->findData(static_cast<int>(f.Mode)) : -1;
            return index >= 0 ? anyCombo->itemText(index) : QString();
        };
        std::array<int, VfoFavorites::SlotCount> sortedSlots{};
        for (int i = 0; i < VfoFavorites::SlotCount; ++i) sortedSlots[i] = i;
        std::stable_sort(sortedSlots.begin(), sortedSlots.end(), [&](int a, int b) {
            const auto& fa = favorites[a];
            const auto& fb = favorites[b];
            const bool emptyA = fa.FrequencyMhz <= 0.0;
            const bool emptyB = fb.FrequencyMhz <= 0.0;
            if (emptyA || emptyB) return !emptyA && emptyB;   // empty ones last, whatever the direction
            int cmp = 0;
            if (column == 0) cmp = fa.FrequencyMhz < fb.FrequencyMhz ? -1 : (fa.FrequencyMhz > fb.FrequencyMhz ? 1 : 0);
            else if (column == 1) cmp = QString::compare(modeText(fa), modeText(fb), Qt::CaseInsensitive);
            else cmp = 0;
            return order == Qt::AscendingOrder ? cmp < 0 : cmp > 0;
        });
        QStringList numbers;
        for (int i = 0; i < VfoFavorites::SlotCount; ++i) {
            mw->_vfoFavoritesRowSlot[i] = sortedSlots[i];
            numbers << QString::number(sortedSlots[i] + 1);
        }
        table->setVerticalHeaderLabels(numbers);
        for (int i = 0; i < VfoFavorites::SlotCount; ++i) mw->RefreshVfoFavoriteRow(i);
    });
    layout->addWidget(table);

    setCentralWidget(central);
}

} // namespace hl2::gui
