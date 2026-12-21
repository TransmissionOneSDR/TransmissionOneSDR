#include "cw_skimmer_window.hpp"
#include "window_options_menu.hpp"
#include <QMenu>

#include <QCheckBox>
#include <QCloseEvent>
#include <QDateTime>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QTableWidget>
#include <QVBoxLayout>

#include <cmath>

#include "table_look_board.hpp"
#include "theme.hpp"

namespace hl2::gui {

namespace {
constexpr int kMaxRows = 500;
constexpr int kColTime = 0, kColFreq = 1, kColWpm = 2, kColSnr = 3, kColText = 4;

bool HasCallSign(const QString& text) {
    // One or two letters/digits, a digit, then one to four letters: W1AW, K5ABC, DL1XYZ, 9A1A, VK2ABC.
    static const QRegularExpression call("\\b[A-Z0-9]{1,2}[0-9][A-Z]{1,4}\\b");
    return call.match(text).hasMatch();
}
} // namespace

CwSkimmerWindow::CwSkimmerWindow(QWidget* parent) : QMainWindow(parent) {
    EnableWindowOptionsMenu(this, {true, {}, {}, true, {}, {}, [this](QMenu& menu) { if (_lookBoard) _lookBoard->AddLookMenu(menu); }});   // right-click: this window's tick boxes and drop-downs, and the look
    OfferHudInOptionsMenu(this, "cwskimmer");
    setWindowTitle("Transmission One SDR - CW Skimmer");
    MarkAsPanel(this);

    auto* central = new QWidget(this);
    auto* layout = new QVBoxLayout(central);

    _enableCheck = new QCheckBox("Skim CW", central);
    _callsOnlyCheck = new QCheckBox("Only lines with a call sign", central);
    _clearButton = new QPushButton("Clear", central);
    _clearButton->setProperty("optionsMenuText", "Clear the list");
    // No control row: these are in the window's right-click menu (user, 2026-11-26).
    for (QWidget* control : {static_cast<QWidget*>(_enableCheck), static_cast<QWidget*>(_callsOnlyCheck), static_cast<QWidget*>(_clearButton)})
        MoveToOptionsMenu(control);
    _status = new QLabel(central);
    layout->addWidget(_status);

    _table = new QTableWidget(0, 5, central);
    _table->setHorizontalHeaderLabels({"UTC", "Frequency (kHz)", "WPM", "SNR (dB)", "Text"});
    _table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    _table->setSelectionBehavior(QAbstractItemView::SelectRows);
    _table->setSelectionMode(QAbstractItemView::SingleSelection);
    _table->verticalHeader()->setVisible(false);
    _table->horizontalHeader()->setStretchLastSection(true);
    _table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);   // "Frequency (kHz)" in full
    layout->addWidget(_table, 1);
    TableLookSpec lookSpec;   // the drawn looks: the frequency, what it says, and the signal strength as the bar
    lookSpec.settingsKey = "cwSkimmerWindow/look";
    lookSpec.title = 1;
    lookSpec.subtitle = {4};
    lookSpec.details = {0, 2};
    lookSpec.meter = 3;
    lookSpec.meterMin = 0.0;
    lookSpec.meterMax = 40.0;
    lookSpec.emptyText = "Nothing decoded yet.";
    _lookBoard = AttachTableLooks(_table, layout, lookSpec);
    setCentralWidget(central);
    setMinimumWidth(520);   // room for every column

    connect(_enableCheck, &QCheckBox::toggled, this, [this](bool on) {
        SetStatus(on ? "Listening..." : "Off");
        QSettings().setValue("cwSkimmerWindow/enabled", on);
        emit EnabledChanged(on);
    });
    connect(_callsOnlyCheck, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue("cwSkimmerWindow/callsOnly", on);
        ApplyFilter();
        SetStatus(_statusText);
    });
    connect(_clearButton, &QPushButton::clicked, this, [this] { _table->setRowCount(0); });
    connect(_table, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        const QTableWidgetItem* item = _table->item(row, kColFreq);
        if (item) emit TuneRequested(item->data(Qt::UserRole).toDouble());
    });

    QSettings settings;
    if (settings.contains("cwSkimmerWindow/geometry")) restoreGeometry(settings.value("cwSkimmerWindow/geometry").toByteArray());
    else resize(820, 420);
    _table->setColumnWidth(kColTime, 60);
    _table->setColumnWidth(kColFreq, 110);
    _table->setColumnWidth(kColWpm, 50);
    _table->setColumnWidth(kColSnr, 70);
    _callsOnlyCheck->setChecked(settings.value("cwSkimmerWindow/callsOnly", false).toBool());
    // The skimmer itself always starts off; a decoder running on every launch should be a choice made in that session.
    SetStatus("Off");
}

// The status line also says what the hidden options are doing, so a filtered list is never a mystery.
void CwSkimmerWindow::SetStatus(const QString& text) {
    _statusText = text;
    QString line = text;
    if (_callsOnlyCheck->isChecked()) line += " - only lines with a call sign";
    if (!_enableCheck->isChecked()) line += " - right-click for options";
    _status->setText(line);
}

bool CwSkimmerWindow::SkimmerEnabled() const { return _enableCheck->isChecked(); }

void CwSkimmerWindow::SetActiveSignals(int count) {
    if (_enableCheck->isChecked()) SetStatus(count > 0 ?QString("Following %1 signal%2").arg(count).arg(count == 1 ? "" : "s") : QString("Listening..."));
}

void CwSkimmerWindow::AddLine(double frequencyHz, double wpm, double snrDb, const QString& text) {
    _table->insertRow(0);
    auto* time = new QTableWidgetItem(QDateTime::currentDateTimeUtc().toString("HH:mm:ss"));
    auto* freq = new QTableWidgetItem(QString::number(frequencyHz / 1000.0, 'f', 2));
    freq->setData(Qt::UserRole, frequencyHz);
    time->setData(Qt::UserRole, ++_nextSerial);
    freq->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    auto* speed = new QTableWidgetItem(QString::number(std::lround(wpm)));
    speed->setTextAlignment(Qt::AlignCenter);
    speed->setData(Qt::UserRole, wpm);
    auto* snr = new QTableWidgetItem(QString::number(std::lround(snrDb)));
    snr->setTextAlignment(Qt::AlignCenter);
    snr->setData(Qt::UserRole, snrDb);
    _table->setItem(0, kColTime, time);
    _table->setItem(0, kColFreq, freq);
    _table->setItem(0, kColWpm, speed);
    _table->setItem(0, kColSnr, snr);
    _table->setItem(0, kColText, new QTableWidgetItem(text));
    _table->setRowHidden(0, _callsOnlyCheck->isChecked() && !HasCallSign(text));
    while (_table->rowCount() > kMaxRows) _table->removeRow(_table->rowCount() - 1);
}

std::vector<CwSkimmerWindow::Line> CwSkimmerWindow::ShownLines() const {
    std::vector<Line> lines;
    for (int row = 0; row < _table->rowCount(); ++row) {
        if (_table->isRowHidden(row)) continue;
        Line line;
        line.serial = _table->item(row, kColTime)->data(Qt::UserRole).toInt();
        line.frequencyHz = _table->item(row, kColFreq)->data(Qt::UserRole).toDouble();
        line.wpm = _table->item(row, kColWpm)->data(Qt::UserRole).toDouble();
        line.snrDb = _table->item(row, kColSnr)->data(Qt::UserRole).toDouble();
        for (int column = kColTime; column <= kColText; ++column) line.cells << _table->item(row, column)->text();
        lines.push_back(std::move(line));
    }
    return lines;
}

double CwSkimmerWindow::LineFrequencyHz(int serial) const {
    for (int row = 0; row < _table->rowCount(); ++row) {
        if (_table->item(row, kColTime)->data(Qt::UserRole).toInt() == serial) return _table->item(row, kColFreq)->data(Qt::UserRole).toDouble();
    }
    return 0.0;
}

bool CwSkimmerWindow::CallsOnly() const { return _callsOnlyCheck->isChecked(); }
QString CwSkimmerWindow::StatusText() const { return _statusText; }
void CwSkimmerWindow::ToggleSkimmer() { _enableCheck->click(); }
void CwSkimmerWindow::ToggleCallsOnly() { _callsOnlyCheck->click(); }
void CwSkimmerWindow::ClearLines() { _table->setRowCount(0); }

void CwSkimmerWindow::ApplyFilter() {
    for (int row = 0; row < _table->rowCount(); ++row) {
        const QTableWidgetItem* text = _table->item(row, kColText);
        _table->setRowHidden(row, _callsOnlyCheck->isChecked() && text && !HasCallSign(text->text()));
    }
}

void CwSkimmerWindow::closeEvent(QCloseEvent* event) {
    QSettings settings;
    settings.setValue("cwSkimmerWindow/geometry", saveGeometry());
    event->ignore();
    hide();
}

} // namespace hl2::gui
