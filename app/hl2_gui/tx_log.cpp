#include "tx_log.hpp"

#include <algorithm>
#include <cstdio>
#include <map>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QTextStream>

#include "hl2/dxcluster/spot_parser.hpp"

namespace hl2::gui {

std::string FormatTxLogLine(const TxLogSample& sample) {
    char buf[96];
    std::snprintf(buf, sizeof(buf), "%lld,%.4f,%.2f,%.2f", static_cast<long long>(sample.epochMs), sample.mhz, sample.forwardWatts, sample.swr);
    return buf;
}

bool ParseTxLogLine(const std::string& line, TxLogSample& out) {
    long long epoch = 0;
    double mhz = 0.0;
    double watts = 0.0;
    double swr = 0.0;
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4996)   // numbers only, no string conversions: nothing to overrun
#endif
    if (std::sscanf(line.c_str(), "%lld,%lf,%lf,%lf", &epoch, &mhz, &watts, &swr) != 4) return false;
#ifdef _MSC_VER
#pragma warning(pop)
#endif
    out.epochMs = epoch;
    out.mhz = mhz;
    out.forwardWatts = watts;
    out.swr = swr;
    return true;
}

std::vector<TxLogBandRow> SummariseTxLog(const std::vector<TxLogSample>& samples, double minWatts) {
    struct Acc {
        TxLogBandRow row;
        double sumWatts = 0.0;
        double sumSwr = 0.0;
        double lowMhz = 1e9;
    };
    std::map<std::string, Acc> byBand;
    for (const TxLogSample& s : samples) {
        if (s.forwardWatts < minWatts) continue;
        std::string band = hl2::dxcluster::SpotParser::FreqToBand(s.mhz * 1000.0);
        if (band.empty()) band = "?";
        Acc& a = byBand[band];
        a.row.band = band;
        ++a.row.samples;
        a.sumWatts += s.forwardWatts;
        a.sumSwr += s.swr;
        a.row.maxWatts = std::max(a.row.maxWatts, s.forwardWatts);
        a.row.maxSwr = std::max(a.row.maxSwr, s.swr);
        a.row.lastEpochMs = std::max(a.row.lastEpochMs, s.epochMs);
        a.lowMhz = std::min(a.lowMhz, s.mhz);
    }
    std::vector<Acc> accs;
    for (auto& [band, a] : byBand) {
        a.row.avgWatts = a.sumWatts / a.row.samples;
        a.row.avgSwr = a.sumSwr / a.row.samples;
        accs.push_back(a);
    }
    std::sort(accs.begin(), accs.end(), [](const Acc& x, const Acc& y) { return x.lowMhz < y.lowMhz; });
    std::vector<TxLogBandRow> rows;
    for (const Acc& a : accs) rows.push_back(a.row);
    return rows;
}

QString TxLogPath() {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    return dir + "/tx_log.csv";
}

std::vector<TxLogSample> TrimTxLogSamples(const std::vector<TxLogSample>& samples, int64_t nowMs, int keepDays) {
    const int64_t cutoff = nowMs - static_cast<int64_t>(keepDays) * 24 * 3600 * 1000;
    std::vector<TxLogSample> kept;
    for (const TxLogSample& s : samples) {
        if (s.epochMs >= cutoff) kept.push_back(s);
    }
    return kept;
}

namespace {
QFile& OpenLogFile() {
    static QFile file;
    return file;
}
bool _trimmedThisRun = false;
}

void CloseTxLog() {
    QFile& file = OpenLogFile();
    if (file.isOpen()) file.close();
}

void AppendTxLogSample(const TxLogSample& sample) {
    QFile& file = OpenLogFile();
    if (!file.isOpen()) {
        if (!_trimmedThisRun) {   // once per run, before the file is opened for appending
            _trimmedThisRun = true;
            const auto all = LoadTxLog();
            const auto kept = TrimTxLogSamples(all, QDateTime::currentMSecsSinceEpoch(), 90);
            if (kept.size() != all.size()) {
                QFile rewrite(TxLogPath());
                if (rewrite.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text)) {
                    for (const TxLogSample& s : kept) {
                        const std::string line = FormatTxLogLine(s) + "\n";
                        rewrite.write(line.data(), static_cast<qint64>(line.size()));
                    }
                }
            }
        }
        file.setFileName(TxLogPath());
        if (!file.open(QIODevice::Append | QIODevice::Text)) return;
    }
    const std::string line = FormatTxLogLine(sample) + "\n";
    file.write(line.data(), static_cast<qint64>(line.size()));
    file.flush();
}

std::vector<TxLogSample> LoadTxLog() {
    std::vector<TxLogSample> out;
    QFile file(TxLogPath());
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return out;
    while (!file.atEnd()) {
        TxLogSample s;
        if (ParseTxLogLine(file.readLine().trimmed().toStdString(), s)) out.push_back(s);
    }
    return out;
}

} // namespace hl2::gui
