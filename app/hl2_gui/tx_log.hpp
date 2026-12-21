#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include <QString>

// Transmit log: one sample per second while transmitting (frequency, forward power in watts, SWR), appended to tx_log.csv in the app's data
// folder, and summarised per band so a slowly rising SWR or a band that never makes its power shows up. The summary is plain data so it can be
// tested without any window.
namespace hl2::gui {

struct TxLogSample {
    int64_t epochMs = 0;
    double mhz = 0.0;
    double forwardWatts = 0.0;
    double swr = 1.0;
};

struct TxLogBandRow {
    std::string band;           // "20M", or "?" when the frequency is outside the ham bands
    int samples = 0;
    double avgWatts = 0.0;
    double maxWatts = 0.0;
    double avgSwr = 0.0;
    double maxSwr = 0.0;
    int64_t lastEpochMs = 0;
};

/// "epochMs,mhz,watts,swr" with fixed decimals.
[[nodiscard]] std::string FormatTxLogLine(const TxLogSample& sample);

/// The reverse; false for a blank or damaged line.
[[nodiscard]] bool ParseTxLogLine(const std::string& line, TxLogSample& out);

/// Per-band summary, ordered by band frequency. Samples with no forward power (below `minWatts`) are ignored so keying without drive does not
/// dilute the averages.
[[nodiscard]] std::vector<TxLogBandRow> SummariseTxLog(const std::vector<TxLogSample>& samples, double minWatts = 0.5);

/// Samples newer than `keepDays` days before `nowMs`, in their original order.
[[nodiscard]] std::vector<TxLogSample> TrimTxLogSamples(const std::vector<TxLogSample>& samples, int64_t nowMs, int keepDays);

[[nodiscard]] QString TxLogPath();
/// Appends one line. The file stays open between samples (one a second while transmitting); the first call of a run also drops lines older than
/// 90 days so the log cannot grow for ever.
void AppendTxLogSample(const TxLogSample& sample);
/// Closes the open log file (before it is deleted, and at exit). The next sample opens it again.
void CloseTxLog();
[[nodiscard]] std::vector<TxLogSample> LoadTxLog();

} // namespace hl2::gui
