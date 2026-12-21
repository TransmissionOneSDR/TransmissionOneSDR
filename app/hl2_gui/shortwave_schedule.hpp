#pragma once

#include <QObject>
#include <QString>

#include <vector>

#include "hl2/swl/eibi.hpp"
#include "spectrum_spot.hpp"

class QNetworkAccessManager;
class QNetworkReply;

/// Shortwave station "spots" from the free EiBi broadcast schedule (eibispace.de): which international broadcasters are scheduled to be
/// on the air right now, shown as labels on the spectrum. This is the published schedule, not a measurement of what is really heard.
/// The schedule file is downloaded on request into the user's data folder and refreshed when it is older than two weeks.
class ShortwaveSchedule final : public QObject {
    Q_OBJECT
public:
    explicit ShortwaveSchedule(QObject* parent = nullptr);

    [[nodiscard]] bool HasSchedule() const { return !_entries.empty(); }
    [[nodiscard]] int EntryCount() const { return static_cast<int>(_entries.size()); }
    [[nodiscard]] QString ScheduleFilePath() const;
    [[nodiscard]] const std::vector<hl2::swl::EibiEntry>& Entries() const { return _entries; }

    /// Loads the saved schedule from disk (no network). Returns false when there is none yet.
    bool LoadFromDisk();
    /// True when there is no saved schedule or it is older than 14 days, or it is for another season.
    [[nodiscard]] bool NeedsDownload() const;
    /// Downloads the schedule for the current season; emits StatusChanged along the way and ScheduleReady when it is loaded.
    void Download();

    /// Labels for every broadcast scheduled on the air now within `halfSpanKhz` of any of the `centresKhz`.
    [[nodiscard]] std::vector<hl2::gui::SpectrumSpot> OnAirNear(const std::vector<double>& centresKhz, double halfSpanKhz) const;
    /// True when `freqHz` is one of the labels last returned by OnAirNear (so a click on it can be tuned as an AM broadcast).
    [[nodiscard]] bool IsShortwaveLabelFrequency(double freqHz) const;

signals:
    void StatusChanged(const QString& text);
    void ScheduleReady();

private:
    void TryDownload(int candidate);
    QString _loadedFile;
    std::vector<hl2::swl::EibiEntry> _entries;
    QNetworkAccessManager* _network = nullptr;
    QNetworkReply* _reply = nullptr;
    mutable std::vector<double> _lastLabelFreqsHz;
};
