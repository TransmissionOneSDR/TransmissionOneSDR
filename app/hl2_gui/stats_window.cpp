#include "stats_window.hpp"
#include "contact_distance.hpp"
#include "window_options_menu.hpp"
#include "readout_boards.hpp"
#include <QMenu>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <unordered_map>
#include <vector>

#include <QCheckBox>
#include <QCloseEvent>
#include <QFontMetrics>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QProgressBar>
#include <QScrollArea>
#include <QSettings>
#include <QVBoxLayout>
#include <QWidget>

#include "hl2/logbook/dxcc_lookup.hpp"
#include "hl2/logbook/geo_math.hpp"
#include "theme.hpp"
#include "window_placement.hpp"

using namespace hl2::logbook;

namespace hl2::gui {

namespace {

/// Deletes every child widget of a layout so a section can be rebuilt
/// from scratch on Refresh() - this window has no long-lived per-row
/// widget state to preserve, so full teardown+rebuild each time is
/// simplest (same "just rebuild it" approach LogbookWindow's own
/// RefreshTable takes with its QTableWidget rows).
void ClearLayout(QLayout* layout) {
    if (!layout) return;
    while (QLayoutItem* item = layout->takeAt(0)) {
        if (QWidget* w = item->widget()) w->deleteLater();
        delete item;
    }
}

QFrame* MakeCard(QWidget* parent, const QString& title, QLabel** outValueLabel) {
    auto* card = new QFrame(parent);
    card->setObjectName("statsCard");
    card->setFrameShape(QFrame::StyledPanel);
    auto* layout = new QVBoxLayout(card);
    auto* titleLabel = new QLabel(title, card);
    titleLabel->setObjectName("captionLabel");
    layout->addWidget(titleLabel);
    auto* valueLabel = new QLabel("0", card);
    valueLabel->setObjectName("statsValue");   // styled by ReapplyTheme(), so it follows the accent and gradient live
    layout->addWidget(valueLabel);
    if (outValueLabel) *outValueLabel = valueLabel;
    return card;
}

QGroupBox* MakeSection(QWidget* parent, const QString& title, QLabel** outHeaderLabel, QVBoxLayout** outBarLayout) {
    auto* group = new QGroupBox(title, parent);
    auto* outer = new QVBoxLayout(group);
    if (outHeaderLabel) {
        // The group box title itself already shows static text; some
        // sections (Award Progress, Top Entities/Countries) need their
        // header re-worded on every Refresh (counts, ham/11m swap) - use
        // an inner QLabel for those instead of the QGroupBox title so it
        // can be updated without rebuilding the whole group.
        auto* header = new QLabel(group);
        header->setObjectName("sectionLabel");
        header->setWordWrap(true);
        outer->addWidget(header);
        *outHeaderLabel = header;
    }
    auto* barLayout = new QVBoxLayout();
    outer->addLayout(barLayout);
    if (outBarLayout) *outBarLayout = barLayout;
    return group;
}

} // namespace

StatsWindow::StatsWindow(MainWindow* mainWindow, QsoRepository* repo, QWidget* parent)
    : QMainWindow(parent), _mainWindow(mainWindow), _repo(repo) {
    EnableWindowOptionsMenu(this, {true, {}, {}, true, {}, {}, [this](QMenu& menu) { if (_scoreBoard) _scoreBoard->AddLookMenu(menu); }});   // right-click: this window's tick boxes and drop-downs, and the look
    OfferHudInOptionsMenu(this, "stats");
    // No home location is seeded: the operator sets their own in Settings > Display > Location and Chat > Home location.
    QSettings settings;

    BuildUi();

    if (settings.contains("statsWindow/geometry")) restoreGeometry(settings.value("statsWindow/geometry").toByteArray());
    hl2::gui::KeepOnAScreen(this); // 2026-11-22: stays on the screen it was on, see window_placement.hpp
}

StatsWindow::~StatsWindow() = default;

void StatsWindow::closeEvent(QCloseEvent* event) {
    QSettings settings;
    settings.setValue("statsWindow/geometry", saveGeometry());
    // "shown" persisted in LogbookWindow::CloseOwnedWindows(), not here
    // (task_8f6a8f22, fixed 2026-09-09) - this closeEvent fires AFTER
    // CloseOwnedWindows() already hid this window during whole-app quit,
    // so capturing "shown" here would always read false.
    event->ignore();
    hide();
}

void StatsWindow::SetLogKey(const std::string& logKey) {
    _logKey = logKey;
    Refresh();
}

// The panel theme plus the summary cards and their numbers: translucent over the floating-panel gradient when that option is on (the same
// card colour the group boxes use), solid otherwise, with the numbers in RX1's light accent.
void StatsWindow::ReapplyTheme() {
    const bool gradient = !PanelGradientCss().isEmpty();
    setStyleSheet(PanelStyleSheet() +
                  QString("\nQFrame#statsCard { background: %1; border: 1px solid #24262b; border-radius: 10px; }"
                          "\nQLabel#statsValue { font-size: 22px; font-weight: 600; color: %2; background: transparent; }\n")
                      .arg(gradient ? QStringLiteral("rgba(21, 23, 27, 135)") : QStringLiteral("#15171b"),
                           AccentLightColor(PanelAccentPresetName()).name()));
    update();
}

void StatsWindow::BuildUi() {
    setWindowTitle("Transmission One SDR Logbook Stats");
    MarkAsPanel(this);   // floating panels follow RX1's accent colour (see theme.hpp)
    ReapplyTheme();
    resize(760, 860);

    auto* scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);

    auto* central = new QWidget(scroll);
    auto* rootLayout = new QVBoxLayout(central);

    // --- Summary cards ---
    auto* cardRow = new QWidget(central);
    auto* cardRowLayout = new QHBoxLayout(cardRow);
    cardRowLayout->setContentsMargins(0, 0, 0, 0);

    cardRowLayout->addWidget(MakeCard(cardRow, "Total QSOs", &_totalCardValue));
    QLabel* entitiesTitle = nullptr;
    auto* entitiesCard = new QFrame(cardRow);
    entitiesCard->setObjectName("statsCard");
    {
        auto* layout = new QVBoxLayout(entitiesCard);
        entitiesTitle = new QLabel("Entities", entitiesCard);
        entitiesTitle->setObjectName("captionLabel");
        layout->addWidget(entitiesTitle);
        _entitiesCardValue = new QLabel("0", entitiesCard);
        _entitiesCardValue->setObjectName("statsValue");
        layout->addWidget(_entitiesCardValue);
    }
    _entitiesCardLabel = entitiesTitle;
    cardRowLayout->addWidget(entitiesCard);

    cardRowLayout->addWidget(MakeCard(cardRow, "Today", &_todayCardValue));
    cardRowLayout->addWidget(MakeCard(cardRow, "QSL Sent / Rcvd", &_qslCardValue));

    _cardRow = cardRow;
    _scoreBoard = new ScoreBoard(central);   // the drawn look of the summary cards (a scoreboard with the award ring)
    rootLayout->addWidget(_scoreBoard);
    rootLayout->addWidget(cardRow);
    _scoreBoard->lookChanged = [this] {
        const bool classic = _scoreBoard->Look() == 0;
        _scoreBoard->setVisible(!classic);
        _cardRow->setVisible(classic);
    };
    _scoreBoard->lookChanged();

    // --- DXCC Award Progress ---
    auto* awardGroup = MakeSection(central, "DXCC Award Progress", &_awardHeaderLabel, &_awardBarLayout);
    // Confirmed-only toggle, 2026-09-28 (feature-audit gap) - see its own
    // header remarks (_awardConfirmedOnlyCheck).
    _awardConfirmedOnlyCheck = new QCheckBox("Confirmed only (QSL Rcvd)", awardGroup);
    connect(_awardConfirmedOnlyCheck, &QCheckBox::toggled, this, [this](bool) { RebuildAwardProgress(); });
    awardGroup->layout()->addWidget(_awardConfirmedOnlyCheck);
    _stillNeededLabel = new QLabel(awardGroup);
    _stillNeededLabel->setWordWrap(true);
    auto* stillNeededScroll = new QScrollArea(awardGroup);
    stillNeededScroll->setWidgetResizable(true);
    stillNeededScroll->setFrameShape(QFrame::NoFrame);
    stillNeededScroll->setMaximumHeight(160);
    stillNeededScroll->setWidget(_stillNeededLabel);
    awardGroup->layout()->addWidget(stillNeededScroll);
    rootLayout->addWidget(awardGroup);

    // --- Best DX ---
    auto* bestDxGroup = MakeSection(central, "Best DX", &_bestDxHeaderLabel, &_bestDxLayout);
    rootLayout->addWidget(bestDxGroup);

    // --- Four bar-chart sections ---
    auto* byBandGroup = MakeSection(central, "By Band", nullptr, &_byBandLayout);
    rootLayout->addWidget(byBandGroup);

    auto* byModeGroup = MakeSection(central, "By Mode", nullptr, &_byModeLayout);
    rootLayout->addWidget(byModeGroup);

    auto* byHourGroup = MakeSection(central, "Most Active Hour (UTC)", nullptr, &_byHourLayout);
    rootLayout->addWidget(byHourGroup);

    auto* topEntitiesGroup = MakeSection(central, "Top Entities", &_topEntitiesHeaderLabel, &_topEntitiesLayout);
    rootLayout->addWidget(topEntitiesGroup);

    // --- Activity trend, 2026-09-28 (feature-audit gap) ---
    auto* activityGroup = MakeSection(central, "Activity (Last 30 Days)", nullptr, &_activityLayout);
    rootLayout->addWidget(activityGroup);

    rootLayout->addStretch();

    scroll->setWidget(central);
    setCentralWidget(scroll);
}

QWidget* StatsWindow::MakeBarRow(const QString& label, double value, double max, const QString& unit) {
    auto* row = new QWidget();
    auto* layout = new QHBoxLayout(row);
    layout->setContentsMargins(0, 2, 0, 2);

    auto* labelWidget = new QLabel(row);
    labelWidget->setFixedWidth(170);
    QFontMetrics fm(labelWidget->font());
    labelWidget->setText(fm.elidedText(label, Qt::ElideRight, 165));
    labelWidget->setToolTip(label);
    layout->addWidget(labelWidget);

    // Fixed track width rather than a resize-dependent layout (the
    // window's own real width isn't known until it's laid out/shown) -
    // this app's own themed QProgressBar (theme.hpp's kFluentStyleSheet)
    // already renders a proportional gradient fill natively from
    // range/value, so it doubles as the "track + fill" bar the plan
    // describes without any custom QFrame-in-QFrame width math.
    auto* bar = new QProgressBar(row);
    bar->setFixedWidth(kBarTrackWidthPx);
    bar->setFixedHeight(16);
    bar->setTextVisible(false);
    bar->setRange(0, 10000);
    int filled = max > 0.0 ? static_cast<int>(std::lround(std::clamp(value / max, 0.0, 1.0) * 10000.0)) : 0;
    bar->setValue(filled);
    layout->addWidget(bar);

    auto* valueLabel = new QLabel(row);
    valueLabel->setFixedWidth(70);
    valueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    valueLabel->setText(QString("%1%2").arg(qRound(value)).arg(unit));
    layout->addWidget(valueLabel);

    return row;
}

void StatsWindow::RebuildSummaryCards(const QsoStatsDetailed& stats) {
    bool isElevenM = (_logKey == "11m");
    _totalCardValue->setText(QString::number(stats.basic.total));
    _entitiesCardLabel->setText(isElevenM ? "Countries" : "Entities");
    _entitiesCardValue->setText(QString::number(stats.basic.entities));
    _todayCardValue->setText(QString::number(stats.todayCount));
    _qslCardValue->setText(QString("%1 / %2").arg(stats.qslSentCount).arg(stats.qslRcvdCount));
    UpdateScoreBoard();
}

void StatsWindow::UpdateScoreBoard() {
    if (!_scoreBoard) return;
    ScoreFigures f;
    f.total = _totalCardValue->text();
    f.entitiesLabel = _entitiesCardLabel->text();
    f.entities = _entitiesCardValue->text();
    f.today = _todayCardValue->text();
    f.qsl = _qslCardValue->text();
    f.awardTitle = _awardTitle;
    f.awardWorked = _awardWorked;
    f.awardTotal = _awardTotal;
    _scoreBoard->Set(f);
}

void StatsWindow::RebuildAwardProgress() {
    bool isElevenM = (_logKey == "11m");
    bool confirmedOnly = _awardConfirmedOnlyCheck && _awardConfirmedOnlyCheck->isChecked();
    std::vector<std::string> worked;
    if (confirmedOnly) {
        worked = isElevenM ? _repo->ConfirmedEntities() : _repo->ConfirmedHamEntities();
    } else {
        worked = isElevenM ? _repo->WorkedEntities() : _repo->WorkedHamEntities();
    }
    std::vector<std::string> total = isElevenM ? ListEntities("11M") : ListHamEntities();

    _awardHeaderLabel->setText(QString("DXCC Award Progress — %1 %2(%3/%4)")
                                    .arg(isElevenM ? "11M/CB" : "Ham")
                                    .arg(confirmedOnly ? "confirmed " : "")
                                    .arg(worked.size())
                                    .arg(total.size()));

    _awardWorked = static_cast<int>(worked.size());
    _awardTotal = static_cast<int>(total.size());
    _awardTitle = QString("%1 %2").arg(isElevenM ? "11M/CB" : "Ham", confirmedOnly ? "confirmed" : "worked");
    UpdateScoreBoard();
    ClearLayout(_awardBarLayout);
    _awardBarLayout->addWidget(MakeBarRow("", static_cast<double>(worked.size()), std::max<double>(1.0, static_cast<double>(total.size()))));

    std::vector<std::string> missing;
    for (const auto& name : total) {
        if (std::find(worked.begin(), worked.end(), name) == worked.end()) missing.push_back(name);
    }
    std::sort(missing.begin(), missing.end()); // ordinal/byte comparison, matches std::string::operator<

    if (missing.empty()) {
        _stillNeededLabel->setText("Still needed (0): — all worked! —");
    } else {
        QStringList parts;
        for (const auto& name : missing) parts << QString::fromStdString(name);
        _stillNeededLabel->setText(QString("Still needed (%1): %2").arg(missing.size()).arg(parts.join(", ")));
    }
}

void StatsWindow::RebuildBestDx() {
    bool isElevenM = (_logKey == "11m");
    ClearLayout(_bestDxLayout);

    QSettings settings;
    if (!settings.contains("stats/homeLat") || !settings.contains("stats/homeLon")) {
        _bestDxHeaderLabel->setText("Best DX");
        _bestDxLayout->addWidget(new QLabel("Set your home location in Settings > Display to see Best DX."));
        return;
    }

    struct DxEntry {
        std::string call;
        std::string dxccName;
        double km;
    };
    std::vector<DxEntry> entries;

    auto rows = _repo->ListQso(_logKey, "", 100000);
    const HomePosition home = ReadHomeLocation();   // once, not for every contact
    for (const auto& q : rows) {
        // The same figure as the logbook's Distance column: the logged grid square if there is one, else the country's centre.
        const auto distance = FindContactDistance(QString::fromStdString(q.call), isElevenM ? "11M" : QString(),
                                                  q.gridSquare.has_value() ? QString::fromStdString(*q.gridSquare) : QString(), home);
        if (!distance) continue;
        const double km = distance->km;
        entries.push_back({q.call, q.dxccName.value_or("?"), km});
    }

    std::sort(entries.begin(), entries.end(), [](const DxEntry& a, const DxEntry& b) { return a.km > b.km; });
    if (entries.size() > 10) entries.resize(10);

    _bestDxHeaderLabel->setText("Best DX");
    if (entries.empty()) {
        _bestDxLayout->addWidget(new QLabel("No worked entities with a known location yet."));
        return;
    }

    double maxKm = entries.front().km;
    for (size_t i = 0; i < entries.size(); i++) {
        QString label = QString("%1. %2 (%3)").arg(i + 1).arg(QString::fromStdString(entries[i].call)).arg(QString::fromStdString(entries[i].dxccName));
        _bestDxLayout->addWidget(MakeBarRow(label, entries[i].km, maxKm, " km"));
    }
}

void StatsWindow::RebuildBarSections(const QsoStatsDetailed& stats) {
    bool isElevenM = (_logKey == "11m");

    // By Band - stats.basic.byBand already comes back ORDER BY n DESC
    // from QsoRepository::Stats, so no re-sort needed here.
    ClearLayout(_byBandLayout);
    {
        double max = stats.basic.byBand.empty() ? 1.0 : static_cast<double>(stats.basic.byBand.front().count);
        for (const auto& b : stats.basic.byBand) {
            QString label = b.band.has_value() ? QString::fromStdString(*b.band) : "?";
            _byBandLayout->addWidget(MakeBarRow(label, b.count, max));
        }
    }

    // By Mode - stats.byMode already comes back ORDER BY n DESC from
    // QsoRepository::StatsDetailed.
    ClearLayout(_byModeLayout);
    {
        double max = stats.byMode.empty() ? 1.0 : static_cast<double>(stats.byMode.front().count);
        for (const auto& m : stats.byMode) {
            QString label = m.mode.has_value() ? QString::fromStdString(*m.mode) : "?";
            _byModeLayout->addWidget(MakeBarRow(label, m.count, max));
        }
    }

    // Most Active Hour - stats.byHour comes back ORDER BY hour (chronological,
    // "00".."23"), deliberately NOT re-sorted by count here: the whole
    // point of an hour-of-day chart is to see the diurnal shape, which a
    // count-descending re-sort would destroy. Bar width still scales
    // against the section's own max count.
    ClearLayout(_byHourLayout);
    {
        int maxCount = 0;
        for (const auto& h : stats.byHour) maxCount = std::max(maxCount, h.count);
        double max = maxCount > 0 ? static_cast<double>(maxCount) : 1.0;
        for (const auto& h : stats.byHour) {
            QString label = QString("%1:00").arg(QString::fromStdString(h.hour));
            _byHourLayout->addWidget(MakeBarRow(label, h.count, max));
        }
    }

    // Top Entities/Countries - stats.topEntities already comes back
    // ORDER BY n DESC LIMIT 10 from QsoRepository::StatsDetailed.
    _topEntitiesHeaderLabel->setText(isElevenM ? "Top Countries" : "Top Entities");
    ClearLayout(_topEntitiesLayout);
    {
        double max = stats.topEntities.empty() ? 1.0 : static_cast<double>(stats.topEntities.front().count);
        for (const auto& e : stats.topEntities) {
            _topEntitiesLayout->addWidget(MakeBarRow(QString::fromStdString(e.dxccName), e.count, max));
        }
    }
}

void StatsWindow::RebuildActivity() {
    // QsosByDate returns a SPARSE list (days with 0 QSOs omitted) - fill
    // the gaps here so the trend reads as a continuous 30-day axis rather
    // than skipping straight over quiet days, which would visually
    // compress the real gaps between active days.
    static constexpr int kDays = 30;
    auto sparse = _repo->QsosByDate(_logKey, kDays);
    std::unordered_map<std::string, int> byDate;
    for (const auto& d : sparse) byDate[d.qsoDate] = d.count;

    auto now = std::chrono::system_clock::now();
    std::vector<std::pair<std::string, int>> series;
    int maxCount = 0;
    for (int i = kDays - 1; i >= 0; i--) {
        std::time_t t = std::chrono::system_clock::to_time_t(now - std::chrono::hours(24 * i));
        std::tm tmUtc{};
#ifdef _WIN32
        gmtime_s(&tmUtc, &t);
#else
        gmtime_r(&t, &tmUtc);
#endif
        char buf[9];
        std::strftime(buf, sizeof(buf), "%Y%m%d", &tmUtc);
        std::string dateKey(buf);
        int count = byDate.count(dateKey) ? byDate[dateKey] : 0;
        maxCount = std::max(maxCount, count);
        char shortBuf[6];
        std::strftime(shortBuf, sizeof(shortBuf), "%d/%m", &tmUtc);
        series.emplace_back(std::string(shortBuf), count);
    }

    ClearLayout(_activityLayout);
    double max = maxCount > 0 ? static_cast<double>(maxCount) : 1.0;
    for (const auto& [label, count] : series) {
        _activityLayout->addWidget(MakeBarRow(QString::fromStdString(label), count, max));
    }
}

void StatsWindow::Refresh() {
    if (!_repo) return;
    auto stats = _repo->StatsDetailed(_logKey);
    RebuildSummaryCards(stats);
    RebuildAwardProgress();
    RebuildBestDx();
    RebuildBarSections(stats);
    RebuildActivity();
}

} // namespace hl2::gui
